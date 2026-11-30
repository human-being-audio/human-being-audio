#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""Give every factory preset the bank's eight macros.

The same eight jobs on every preset, so a player learns them once:

  1 Tone      opens the filter (and Filter 2 when it has its own cutoff)
  2 Snarl     resonance
  3 Grit      drive
  4 Motion    LFO 1 depth (and its rate, when it is not tempo-synced)
  5 Detune / Morph   the oscillator's own timbre control: swarm detune, else the morph
  6 Weight    sub level
  7 Envelope  filter envelope amount
  8 Space     reverb and delay

Every route adds to what the preset already does (Motion deepens a negative LFO depth the same way)
and every macro starts at zero, so each preset sounds exactly as it was
designed until a macro is turned up. Presets that already have routes keep them, first.

Usage: tools/assign_macros.py [--check]   (from products/valence)
"""

import json
import pathlib
import sys

PRESETS = pathlib.Path(__file__).resolve().parent.parent / "presets"
SLOTS = 16
SYNCED = {"Sync Sine", "Sync Tri", "Sync Saw", "Sync Square", "Sync S&H", "Sync Custom"}
HYPER = {"HyperSaw", "HyperPulse"}


def routes_for(p):
    """(macro, destination, amount, essential) for one preset's parameters."""
    mode = p.get("osc1Mode", "HyperSaw")
    out = [(1, "Cutoff 1", 0.5, True)]
    if p.get("filt2Type", "LP 12") != "Bypass" and not p.get("cutoffLink", False):
        out.append((1, "Cutoff 2", 0.35, False))
    out.append((2, "Res 1", 0.45, True))
    out.append((3, "Drive", 0.6, True))
    # Deeper the way the preset already moves: a negative depth grows more negative.
    depth_sign = -1.0 if p.get("lfo1Amt", 0.12) < 0 else 1.0
    out.append((4, "LFO1 Depth", 0.5 * depth_sign, True))
    if p.get("lfo1Shape", "Sine") not in SYNCED:
        out.append((4, "LFO1 Rate", 0.35, False))
    if mode in HYPER:
        out += [(5, "Detune", 0.5, True), (5, "Spread", 0.4, False)]
        timbre = "Detune"
    else:  # tables, and Classic VA, whose morph moves its wave shape (Shape/PW only touches its pulse)
        out.append((5, "WT Morph", 0.6, True))
        timbre = "Morph"
    out.append((6, "Sub", 0.6, True))
    out.append((7, "Env Amt", 0.5, True))
    out += [(8, "Reverb", 0.55, True), (8, "Delay", 0.4, False)]
    names = ["Tone", "Snarl", "Grit", "Motion", timbre, "Weight", "Envelope", "Space"]
    return names, out


def assign(path, check):
    text = path.read_text()
    preset = json.loads(text)
    if "macroNames" in preset:
        return False
    names, routes = routes_for(preset)
    kept = [e for e in preset.get("modMatrix", []) if e.get("source", "Off") != "Off" and abs(e.get("amount", 0)) > 1e-4]
    # Drop the optional second routes first if the matrix would overflow.
    while len(kept) + len(routes) > SLOTS:
        optional = [i for i, r in enumerate(routes) if not r[3]]
        if not optional:
            raise SystemExit(f"{path.name}: {len(kept)} existing routes leave no room for the macros")
        routes.pop(optional[-1])
    matrix = kept + [{"source": f"Macro {m}", "dest": d, "amount": a} for m, d, a, _ in routes]
    if check:
        return True
    if "modMatrix" in preset:
        # Rewrite: the existing matrix may carry empty slots that would push the macros off the end.
        preset["macroNames"] = names
        preset["modMatrix"] = matrix
        path.write_text(json.dumps(preset, indent=4) + "\n")
    else:
        # Append, leaving every existing line exactly as it was, in the layout clang-format gives JSON
        # (one element per line), which CI checks.
        body = text.rstrip()
        assert body.endswith("}")
        added = json.dumps({"macroNames": names, "modMatrix": matrix}, indent=4)
        path.write_text(body[:-1].rstrip() + ",\n" + added[2:].rstrip()[:-1].rstrip() + "\n}\n")
    return True


def main():
    check = "--check" in sys.argv
    pending = [p.name for p in sorted(PRESETS.glob("*.json")) if assign(p, check)]
    if check and pending:
        raise SystemExit("presets without macros: " + ", ".join(pending))
    print(f"{len(pending)} presets {'need' if check else 'given'} macros")


if __name__ == "__main__":
    main()
