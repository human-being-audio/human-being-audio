# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
# /// script
# requires-python = ">=3.11"
# dependencies = ["cbor2==6.3.0", "mido==1.3.3"]
# ///
"""Score Afterbar's saved experiments offline. Dependencies are cbor2 and mido."""

import json
import statistics
from pathlib import Path

import cbor2
import mido

total = 0.0
for arm in ("full", "vary", "final"):
    groups = [Path(arm, str(i)) for i in range(8)]
    runs = [json.loads((d / "response.json").read_text()) for d in groups]
    cost = sum(r["usd"] for r in runs)
    total += cost
    print(
        arm,
        f"${cost:.7f}",
        "median seconds",
        round(statistics.median(r["seconds"] for r in runs), 2),
        "output",
        sum(r["usage"]["output_tokens"] for r in runs),
        "read",
        sum(r["usage"]["input_tokens_details"]["cached_tokens"] for r in runs),
    )
    kept = 0
    vectors = set()
    changed = [[], [], []]
    hooks = 0
    sentences = 0
    for folder, row in zip(groups, runs, strict=True):
        s = cbor2.loads((folder / "source.afterbar").read_bytes())
        src = s["tracks"][s["focus"]]["a"]
        original = src["notes"]
        width = 3840 * s["clock"][1] // s["clock"][2]
        updated = cbor2.loads((folder / "result.afterbar").read_bytes()) if arm != "full" else None
        for j, p in enumerate(row["score"]["parts"]):
            if arm == "full":
                assert p["track"] == s["focus"] + 1 and len(p["bars"]) == src["bars"]
                notes = [
                    [bar * width + t, k, length, v]
                    for bar, b in enumerate(p["bars"])
                    for t, k, length, v in zip(*[iter(b)] * 4, strict=True)
                ]
            else:
                assert updated is not None
                c = updated["tracks"][s["focus"]]["takes"][j]["clip"]
                assert src.get("bends") == c.get("bends")
                notes = c["notes"]
                assert p["pitches"] == [n[1] for n in notes]
            pitches = tuple(n[1] for n in notes)
            vectors.add((row["fixture"], pitches))
            changes = sum(n[1] != o[1] for n, o in zip(notes, original, strict=False))
            changed[j].append(changes / len(notes))
            kept += sum((n[0], *n[2:]) == (o[0], *o[2:]) for n, o in zip(notes, original, strict=False))
            if row["fixture"] < 2:
                hooks += notes[:2] == original[:2]
            sentences += p["idea"].strip().endswith((".", "!", "?"))
    print(
        " exact note slots",
        kept,
        "of 750, unique pitch lists",
        len(vectors),
        "of 24, bass/lead two-note hooks",
        hooks,
        "of 12, ideas ending in punctuation",
        sentences,
        "of 24",
    )
    print(
        " average share of pitches changed",
        *[round(statistics.mean(col), 3) for col in changed],
    )
for arm in ("tap", "wave", "hints", "tuned", "inversions"):
    roots = tones = chord_starts = 0
    roles = [0, 0, 0]
    cost = 0
    for i in range(6):
        folder = Path(arm, str(i))
        stats = json.loads((folder / "result.json").read_text())
        s = cbor2.loads((folder / "result.afterbar").read_bytes())
        reference = cbor2.loads(Path("tuned", str(i), "result.afterbar").read_bytes())
        assert reference["tracks"][2]["a"] == s["tracks"][2]["a"]
        assert reference["tracks"][1]["a"] == s["tracks"][1]["a"]
        source = s["tracks"][1]["a"]["notes"]
        assert {n[1] for n in source} == {36}
        for t in range(3):
            midi = mido.MidiFile(folder / f"{t}.mid")
            assert midi.ticks_per_beat == 960
            tick = 0
            starts = []
            ends = []
            for msg in midi.tracks[0]:
                tick += msg.time
                if msg.type == "note_on" and msg.velocity:
                    starts.append((tick, msg.note, msg.velocity))
                elif msg.type in ("note_on", "note_off"):
                    ends.append((tick, msg.note))
            notes = s["tracks"][1]["takes"][t]["clip"]["notes"]
            assert starts == [(n[0], n[1], n[3]) for n in notes]
            assert ends == [(n[0] + n[2], n[1]) for n in notes]
            assert [(n[0], *n[2:]) for n in notes] == [(n[0], *n[2:]) for n in source]
            for b, chord in enumerate(stats["targets"]):
                attacks = [n[1] % 12 for n in notes if n[0] // 3840 == b]
                assert len(attacks) == 6
                roots += attacks[0] == chord[0]
                chord_starts += attacks[0] in chord
                roles[t] += attacks[0] == chord[t]
                tones += sum(pc in chord for pc in attacks)
        cost += stats["usd"]
    total += cost
    print(arm, "roots", roots, "of 72, chord tones", tones, "of 432", f"${cost:.6f}")
    print(" chord-tone starts", chord_starts, "of 72")
    if arm == "inversions":
        print(" requested roots, thirds and fifths out of 24 each", *roles)
print("Estimated total for 54 calls", f"${total:.7f}")
