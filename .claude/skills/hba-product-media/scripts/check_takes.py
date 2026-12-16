#!/usr/bin/env python3
# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy==2.5.5"]
# ///
"""Check takes before editing: is the take complete, where is bar 1, is the plug-in window where the edit
expects it, is there sound everywhere it should be (no dropouts) and nowhere it shouldn't (no drone between
hits), and how many bars are usable.

Usage: check_takes.py <work dir> <plug-in window title prefix> [--bpm 172] [--grid] [take ...]
  --grid   also report how far each hit sits from the 16th-note grid (for drum/kick takes)
"""

import argparse
import struct
import sys
from pathlib import Path

import numpy as np
from media_common import SR, take


def png_size(path):
    with open(path, "rb") as f:
        return struct.unpack(">II", f.read(24)[16:24])


def hidden_stills(stills):
    """Count plug-in stills (p-*.png) that snap wrote as the full composite because the window was gone."""
    if not stills.exists():
        return 0
    composite = {png_size(p) for p in stills.glob("f-*.png")}
    return sum(1 for p in stills.glob("p-*.png") if png_size(p) in composite)


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("work")
    ap.add_argument("title", help="plug-in window title prefix, e.g. 'Datum/'")
    ap.add_argument("takes", nargs="*")
    ap.add_argument("--bpm", type=float, default=172.0)
    ap.add_argument("--grid", action="store_true")
    a = ap.parse_args()
    work, title = Path(a.work).expanduser(), a.title
    bar = 240.0 / a.bpm
    names = a.takes or sorted(p.stem for p in (work / "takes").glob("*.mov"))
    for name in names:
        log = (work / "takes" / f"{name}.log").read_text()
        if "REC_CLOSED" not in log:
            print(f"{name}: not finished (no REC_CLOSED in the log yet)")
            continue
        tk = take(work, name, title)
        x, on = tk["audio"], tk["onset"]
        env = np.abs(x).max(axis=1)
        last = len(env) - int(np.argmax(env[::-1] > 10 ** (-45 / 20)))
        w = int(0.05 * SR)
        r = 20 * np.log10(np.array([np.sqrt((x[k * w : (k + 1) * w] ** 2).mean()) for k in range(len(x) // w)]) + 1e-12)
        body = r[int(on / 0.05) + 2 : int(last / SR / 0.05) - 2]
        stills = work / "stills" / name
        n_p = len(list(stills.glob("p-*.png"))) if stills.exists() else 0
        print(
            f"{name}: {len(x) / SR:.1f} s, bar 1 at {on:.3f} s, {(last / SR - on) / bar:.1f} bars of sound, "
            f"sync {tk['d'] * 1000:.1f} ms, rms {20 * np.log10(np.sqrt((x**2).mean()) + 1e-12):.1f} dB, "
            f"quietest 50 ms {body.min() if len(body) else float('nan'):.0f} dB, window {tk['rect']}, stills {n_p}"
        )
        if on < 0.05:
            print(
                f"  ! sound from the very first sample: the plug-in plays before the transport. Gate it "
                f"(automate a run/hold parameter 0 -> 1 at beat 0.02) or set takes.{name}.onset by hand."
            )
        if tk["rect"] is None:
            print(f"  ! no '{title}' window when recording started: the plug-in window was hidden")
        n_hidden = hidden_stills(stills)
        if n_hidden:
            print(
                f"  ! {n_hidden} of {n_p} plug-in stills are the full composite: the plug-in window hid mid-take "
                f"(another app took focus from Live). Redo the take with Live left in front."
            )
        if a.grid:
            st = bar / 16
            idx = np.flatnonzero(env > 10 ** (-45 / 20))
            hits, prev = [], -(10**9)
            for j in idx:
                if j - prev > int(0.02 * SR):
                    hits.append(j / SR)
                prev = j
            steps = [(h - on) / st for h in hits if h > on - st / 2]
            dev = [(s - round(s)) * st * 1000 for s in steps]
            pat = sorted({int(round(s)) % 16 for s in steps})
            if dev:
                print(
                    f"  grid: {len(dev)} hits on steps {pat}, deviation median {np.median(dev):.1f} ms "
                    f"(min {min(dev):.1f}, max {max(dev):.1f})"
                )


if __name__ == "__main__":
    main()
