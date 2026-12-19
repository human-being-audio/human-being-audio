# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
"""Score the generated notes in the current Afterbar listening study directory."""

import json
from pathlib import Path

ECHO_TICKS = 350  # bounce() in Listening.cpp


def read(arm, case, side):
    name = f"{case}-{side if arm != 'midi' else 0}.json"
    return json.loads((Path(arm) / name).read_text())


def score(row, side):
    # Replay the one MIDI-only answer against each complementary backing.
    targets = row["answers"]
    others = [t + (960 if t % 1920 == 480 else -960) for t in targets]
    if side != row["side"]:
        targets, others = others, targets
    notes = row["notes"]
    hits = empty = extra = 0
    for i, target in enumerate(targets):
        starts = [n[0] for n in notes if n[0] // 1920 == i]
        hits += len(starts) == 1 and abs(starts[0] - target) <= 60
        empty += not starts
        extra += len(starts) > 1

    def near(times):
        return sum(any(abs(n[0] - t) <= 120 for t in times) for n in notes)

    overlap = [
        sum(max(0, min(start + length, t + ECHO_TICKS) - max(start, t)) for t in others)
        for start, _, length, _ in notes
    ]
    return (hits, empty, extra, near(targets), near(others), len(notes), sum(overlap), sum(t > 0 for t in overlap))


def results():
    total = 0
    for arm in ("midi", "print", "guidance", "measured"):
        if not Path(arm).is_dir():
            continue
        sides = [0] if arm == "midi" else [0, 1]
        rows = [read(arm, i, side) for i in range(6) for side in sides]
        cost = sum(row["usd"] for row in rows)
        total += cost
        print(arm, sum(len(row["usage"]) for row in rows), "calls", f"${cost:.6f}")
        for i in (0, 3):
            data = [score(read(arm, trial, side), side) for trial in range(i, i + 3) for side in (0, 1)]
            hits, empty, extra, good, bad, n, ticks, touching = map(sum, zip(*data))
            print(
                "  exact" if i == 0 else "  open ",
                f"{hits}/24 single answers",
                f"{empty} empty, {extra} multi, {n} notes, {good} at gap, {bad} near echo,",
                f"{touching} touching echo, {ticks}/{24 * ECHO_TICKS} ticks",
            )
    print(f"Keyboard trials ${total:.6f}")


if __name__ == "__main__":
    results()
