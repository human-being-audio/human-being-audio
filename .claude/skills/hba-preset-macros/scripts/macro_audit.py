#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy==2.5.5"]
# ///
"""Audit every factory preset's macros: render each preset at rest and with each macro at half and full
travel, and check that every macro is audible across its whole travel without jumping the level, that the
preset leaves matrix slots free, and (with --baseline) that it still sounds exactly as it did at rest — or, when
it does not, how far it moved (with --baseline-render, the presets as they were through the renderer as it was:
what an engine change does to the bank).

Product-agnostic: you give it the product's offline renderer as a command template.

  uv run macro_audit.py --render 'products/tract-form/build/engine/tools/tf-render --preset {preset} \\
      --out {wav} --seconds 3 --os 4' --slots 48 --free 4 --params-key params \\
      products/tract-form/presets/*.json

  uv run macro_audit.py --render 'products/hba-2x9/build/engine/tools/vl-render {wav} --preset {preset} \\
      --phrase {phrase}' --phrase 'Leads,Plucks=lead;Pads,Keys=chord;*=bass' --slots 32 --free 4 \\
      products/hba-2x9/presets/*.json

Placeholders in --render: {preset} (a temporary preset file), {wav} (where to write), {phrase} (from the
preset's "category" through --phrase). A macro is set by writing its key ("macro1".."macro8", see --key)
into a temporary copy of the preset — at the top level, or inside the object --params-key names for a preset
that nests its values ("params") — so the renderer must load macro values from preset JSON. If no macro
changes the render at all, the audit says so: the renderer is not reading what it writes.

The renderer must render a fixed length whatever the preset (a one-shot's natural length follows its decay,
which would move its RMS with every macro that changes the tail).

How a change is measured (each in dB, mean absolute change):
  D       third-octave bands per ~85 ms frame, mid and side (side weighted 0.6) and an energy-weighted mid
          term, over the cells within 60 dB of the rest render's loudest: what you hear change.
  fine    1/12-octave mid bands: sees a pitch move (glide, slide) that a third-octave band hides.
  attack  the first 300 ms at a fine hop: sees a punch or a snap that lives only in the onset.
  band    the largest move of one band in the time-averaged spectrum: sees a notch or a resonance swept.
A macro passes when, against rest, max(D, attack) >= 2.0 at full travel (or fine >= 2.5, or band >= 6),
>= 1.0 at half (or fine >= 1.5, or band >= 3), and the second half still moves it (half -> full >= 0.8,
or fine >= 1.0, or band >= 3); and its level
stays within +3 dB of rest (RMS, peak and the loudest 100 ms) and above -9 dB RMS. Macros named in
--length (Decay, Tail, Boom, Release...) may raise RMS by lengthening the note; their peak still counts.
The summary ends with the bank's level at rest (RMS, peak, loudest 100 ms): spread, quietest and loudest.
Exit status 1 when anything fails.
"""

from __future__ import annotations

import argparse
import concurrent.futures
import hashlib
import json
import os
import pathlib
import shlex
import subprocess
import sys
import tempfile

import numpy as np

NFFT = 4096


# ---- Audio -------------------------------------------------------------------------------------------


def read_wav(path: str) -> tuple[np.ndarray, int, str]:
    """Samples (frames x channels, float64), sample rate, and a digest of the sample data."""
    data = pathlib.Path(path).read_bytes()
    if data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise ValueError(f"{path}: not a WAV file")
    pos, fmt = 12, None
    while pos + 8 <= len(data):
        cid, size = data[pos : pos + 4], int.from_bytes(data[pos + 4 : pos + 8], "little")
        body = data[pos + 8 : pos + 8 + size]
        if cid == b"fmt ":
            tag, channels, rate = (
                int.from_bytes(body[0:2], "little"),
                int.from_bytes(body[2:4], "little"),
                int.from_bytes(body[4:8], "little"),
            )
            bits = int.from_bytes(body[14:16], "little")
            if tag == 0xFFFE:  # WAVE_FORMAT_EXTENSIBLE: the real tag opens the sub-format GUID
                tag = int.from_bytes(body[24:26], "little")
            fmt = (tag, channels, rate, bits)
        elif cid == b"data" and fmt:
            tag, channels, rate, bits = fmt
            if tag == 3 and bits == 32:
                x = np.frombuffer(body, dtype="<f4").astype(np.float64)
            elif tag == 3 and bits == 64:
                x = np.frombuffer(body, dtype="<f8").copy()
            elif tag == 1 and bits == 16:
                x = np.frombuffer(body, dtype="<i2").astype(np.float64) / 32768.0
            elif tag == 1 and bits == 24:
                b = np.frombuffer(body, dtype=np.uint8).reshape(-1, 3).astype(np.int32)
                v = b[:, 0] | (b[:, 1] << 8) | (b[:, 2] << 16)
                x = np.where(v >= 1 << 23, v - (1 << 24), v).astype(np.float64) / float(1 << 23)
            else:
                raise ValueError(f"{path}: unsupported WAV format (tag {tag}, {bits} bit)")
            x = x.reshape(-1, channels)
            if channels == 1:
                x = np.repeat(x, 2, axis=1)
            return x[:, :2], rate, hashlib.sha1(body).hexdigest()
        pos += 8 + size + (size & 1)
    raise ValueError(f"{path}: no audio data")


def band_matrix(rate: int, per_octave: int, lo_hz: float, hi_hz: float) -> np.ndarray:
    freqs = np.fft.rfftfreq(NFFT, 1.0 / rate)
    count = int(np.floor(np.log2(hi_hz / lo_hz) * per_octave)) + 1
    centres = lo_hz * 2.0 ** (np.arange(count) / per_octave)
    half = 2.0 ** (0.5 / per_octave)
    rows = [((freqs >= c / half) & (freqs < c * half)).astype(np.float64) for c in centres if c * half < rate / 2]
    return np.array([r for r in rows if r.any()])


def bands(x: np.ndarray, masks: np.ndarray, hop: int) -> np.ndarray:
    n = 1 + max(0, (len(x) - NFFT) // hop)
    if len(x) < NFFT:
        x = np.pad(x, (0, NFFT - len(x)))
    win = np.hanning(NFFT)
    frames = np.stack([x[i * hop : i * hop + NFFT] * win for i in range(n)])
    power = np.abs(np.fft.rfft(frames, axis=1)) ** 2
    return 10.0 * np.log10(power @ masks.T + 1e-20)


class Render:
    """What the measures need from one render."""

    def __init__(self, path: str):
        x, rate, self.digest = read_wav(path)
        hop = max(256, round(rate * 0.0427))  # ~85 ms frames at half overlap
        third = band_matrix(rate, 3, 25.0, 16000.0)
        twelfth = band_matrix(rate, 12, 25.0, 8000.0)
        mid, side = 0.5 * (x[:, 0] + x[:, 1]), 0.5 * (x[:, 0] - x[:, 1])
        self.mid, self.side = bands(mid, third, hop), bands(side, third, hop)
        self.fine = bands(mid, twelfth, hop)
        self.onset = bands(mid[: int(0.3 * rate) + NFFT], third, max(64, rate // 187))
        self.rms = 10.0 * np.log10(np.mean(x**2) + 1e-20)
        self.peak = 20.0 * np.log10(np.max(np.abs(x)) + 1e-20)
        w = max(1, rate // 10)
        blocks = x[: len(x) // w * w]
        st = np.sqrt(np.mean(blocks.reshape(-1, w * 2) ** 2, axis=1)) if len(blocks) else np.zeros(1)
        self.loudest = 20.0 * np.log10(float(st.max()) + 1e-20)


def change(a: Render, b: Render, ref: Render) -> dict:
    """How far b is from a, measured against the rest render `ref`'s level."""

    def cells(x: np.ndarray, y: np.ndarray, floor: float) -> float:
        n = min(len(x), len(y))
        x, y = np.maximum(x[:n], floor), np.maximum(y[:n], floor)
        active = np.maximum(x, y) > floor + 6.0
        return float(np.abs(x - y)[active].mean()) if active.any() else 0.0

    floor = float(ref.mid.max()) - 60.0
    n = min(len(a.mid), len(b.mid))
    x, y = np.maximum(a.mid[:n], floor), np.maximum(b.mid[:n], floor)
    weight = 10.0 ** (np.maximum(x, y) / 10.0)
    weighted = float((np.abs(x - y) * weight).sum() / weight.sum()) if weight.sum() > 0 else 0.0
    d = max(cells(a.mid, b.mid, floor), 0.6 * cells(a.side, b.side, floor), weighted)
    # The largest move of one band in the time-averaged spectrum, among bands within 40 dB of the loudest:
    # a notch swept or a resonance raised changes one band a lot and the average little.
    avg_a = 10.0 * np.log10(np.mean(10.0 ** (x / 10.0), axis=0))
    avg_b = 10.0 * np.log10(np.mean(10.0 ** (y / 10.0), axis=0))
    loud = np.maximum(avg_a, avg_b) > max(avg_a.max(), avg_b.max()) - 40.0
    return {
        "D": d,
        "band": float(np.max(np.abs(avg_a - avg_b)[loud])) if loud.any() else 0.0,
        "fine": cells(a.fine, b.fine, float(ref.fine.max()) - 60.0),
        "attack": cells(a.onset, b.onset, float(ref.onset.max()) - 60.0),
        "rms": b.rms - a.rms,
        "peak": b.peak - a.peak,
        "loudest": b.loudest - a.loudest,
    }


# ---- Rendering ---------------------------------------------------------------------------------------


def phrase_for(category: str, mapping: str) -> str:
    fallback = ""
    for rule in filter(None, (r.strip() for r in mapping.split(";"))):
        names, _, phrase = rule.partition("=")
        for name in (n.strip() for n in names.split(",")):
            if name == "*":
                fallback = phrase.strip()
            elif name == category:
                return phrase.strip()
    return fallback


def render(template: str, preset: dict, phrase: str, workdir: str) -> Render:
    with tempfile.TemporaryDirectory(dir=workdir) as td:
        pj, wav = os.path.join(td, "preset.json"), os.path.join(td, "out.wav")
        pathlib.Path(pj).write_text(json.dumps(preset))
        # The template is split once into arguments and each is filled in: no shell is involved.
        cmd = [arg.format(preset=pj, wav=wav, phrase=phrase) for arg in shlex.split(template)]
        done = subprocess.run(cmd, check=False, capture_output=True, text=True)
        if done.returncode != 0 or not os.path.exists(wav):
            raise RuntimeError(f"render failed ({done.returncode}): {shlex.join(cmd)}\n{done.stderr[-800:]}")
        return Render(wav)


# ---- The audit ---------------------------------------------------------------------------------------


def audit_preset(path: pathlib.Path, args, pool) -> dict:
    preset = json.loads(path.read_text())
    phrase = phrase_for(preset.get("category", ""), args.phrase)
    names = list(preset.get("macroNames", []))
    keys = [args.key.format(k=k) for k in range(1, args.macros + 1)]

    def values_of(p: dict) -> dict:
        if not args.params_key:
            return p
        inner = p.get(args.params_key)
        return inner if isinstance(inner, dict) else {}

    def variant(values: dict) -> dict:
        v = json.loads(json.dumps(preset))  # a deep copy
        if args.params_key:
            v.setdefault(args.params_key, {})
            v[args.params_key].update(values)
        else:
            v.update(values)
        return v

    rest_values = dict.fromkeys(keys, 0.0)
    jobs = {"rest": variant(rest_values)}
    for i, k in enumerate(keys):
        for travel in (0.5, 1.0):
            jobs[(i, travel)] = variant({**rest_values, k: travel})
    if args.baseline:
        old = pathlib.Path(args.baseline) / path.name
        if old.exists():
            jobs["baseline"] = json.loads(old.read_text())
            jobs["as-is"] = preset
    with tempfile.TemporaryDirectory(prefix="macro-audit-") as work:
        futures = {
            key: pool.submit(
                render, (args.baseline_render or args.render) if key == "baseline" else args.render, p, phrase, work
            )
            for key, p in jobs.items()
        }
        renders = {key: f.result() for key, f in futures.items()}
    rest = renders["rest"]

    report = {
        "preset": path.name,
        "phrase": phrase,
        "problems": [],
        "macros": [],
        "level": {"rms": rest.rms, "peak": rest.peak, "loudest": rest.loudest},
    }
    stored = [values_of(preset).get(k, 0.0) for k in keys]
    if any(abs(float(s)) > 1e-9 for s in stored):
        report["problems"].append(f"macros do not rest at 0 ({stored})")
    if "baseline" in renders and renders["baseline"].digest != renders["as-is"].digest:
        moved = change(renders["baseline"], renders["as-is"], renders["baseline"])
        report["baseline"] = moved
        report["problems"].append(
            f"sounds different at rest from the baseline: D {moved['D']:.1f}, attack {moved['attack']:.1f}, "
            f"fine {moved['fine']:.1f}, band {moved['band']:.1f}; RMS {moved['rms']:+.1f}, peak {moved['peak']:+.1f}, "
            f"loudest 100 ms {moved['loudest']:+.1f} dB"
        )
    if all(renders[(i, 1.0)].digest == rest.digest for i in range(len(keys))):
        report["problems"].append(
            "no macro changes the render at all: does the renderer read the macro values "
            "where they are written (--key, --params-key)?"
        )
    routes = preset.get("modMatrix", [])
    if args.slots and len(routes) > args.slots - args.free:
        report["problems"].append(f"uses {len(routes)} of {args.slots} matrix slots (leave {args.free} free)")
    if len(names) != args.macros:
        report["problems"].append(f"names {len(names)} macros, not {args.macros}")
    for i, name in enumerate(names[: args.macros]):
        if not name or not name.isalpha() or not name[0].isupper() or len(name) > args.name_length:
            report["problems"].append(
                f"macro {i + 1} name {name!r}: one capitalised word of at most {args.name_length} letters"
            )

    length = {n.strip().lower() for n in args.length.split(",") if n.strip()}
    for i, _key in enumerate(keys):
        name = names[i] if i < len(names) else f"Macro {i + 1}"
        half = change(rest, renders[(i, 0.5)], rest)
        full = change(rest, renders[(i, 1.0)], rest)
        late = change(renders[(i, 0.5)], renders[(i, 1.0)], rest)

        def heard(c):
            return max(c["D"], c["attack"])

        fails = []
        if heard(full) < 2.0 and full["fine"] < 2.5 and full["band"] < 6.0:
            fails.append("inaudible at full travel")
        if heard(half) < 1.0 and half["fine"] < 1.5 and half["band"] < 3.0:
            fails.append("does little in its first half")
        if heard(late) < 0.8 and late["fine"] < 1.0 and late["band"] < 3.0:
            fails.append("does little in its second half")
        lengthens = name.lower() in length
        for label, c in (("half", half), ("full", full)):
            if (c["rms"] > 3.0 and not lengthens) or c["peak"] > 3.0 or (c["loudest"] > 3.0 and not lengthens):
                fails.append(
                    f"level jumps at {label} travel (RMS {c['rms']:+.1f}, peak {c['peak']:+.1f}, "
                    f"loudest 100 ms {c['loudest']:+.1f} dB)"
                )
                break
        if full["rms"] < -9.0:
            fails.append(f"drops the level {full['rms']:.1f} dB")
        report["macros"].append({"slot": i + 1, "name": name, "half": half, "full": full, "late": late, "fails": fails})
    return report


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("presets", nargs="+", help="preset JSON files")
    ap.add_argument("--render", required=True, help="renderer command with {preset}, {wav} and optionally {phrase}")
    ap.add_argument("--phrase", default="", help="category to phrase, e.g. 'Leads,Plucks=lead;Pads=chord;*=bass'")
    ap.add_argument("--key", default="macro{k}", help="a macro's key in the preset JSON (default macro{k})")
    ap.add_argument("--macros", type=int, default=8)
    ap.add_argument("--slots", type=int, default=0, help="matrix slots the product has (0: don't check)")
    ap.add_argument("--free", type=int, default=3, help="slots each preset must leave free for the player")
    ap.add_argument("--name-length", type=int, default=9)
    ap.add_argument(
        "--params-key", default="", help="the object the preset keeps its values in, if not the top level (e.g. params)"
    )
    ap.add_argument(
        "--length",
        default="Decay,Tail,Release,Boom,Sustain,Ring,Room,Rattle",
        help="macro names allowed to raise RMS by lengthening the note",
    )
    ap.add_argument("--baseline", help="a directory of the presets as they were, to check rest is unchanged")
    ap.add_argument(
        "--baseline-render",
        help="the renderer for the --baseline presets (default --render): a build from before an engine "
        "change shows how far that change moves each preset at rest",
    )
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    ap.add_argument("--json", help="write the full report here")
    args = ap.parse_args()

    failed = 0
    reports = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        for preset in sorted(args.presets):
            r = audit_preset(pathlib.Path(preset), args, pool)
            reports.append(r)
            bad = r["problems"] or any(m["fails"] for m in r["macros"])
            failed += bool(bad)
            cells = "  ".join(
                f"{m['name'][:9]:>9s} {max(m['full']['D'], m['full']['attack']):4.1f}" + ("!" if m["fails"] else " ")
                for m in r["macros"]
            )
            print(f"{'FAIL' if bad else 'ok  '} {r['preset'][:30]:30s} {cells}", flush=True)
            for p in r["problems"]:
                print(f"       {p}")
            for m in r["macros"]:
                for f in m["fails"]:
                    print(f"       M{m['slot']} {m['name']}: {f}")
    if args.json:
        pathlib.Path(args.json).write_text(json.dumps(reports, indent=1))
    if reports:
        for measure in ("rms", "peak", "loudest"):
            levels = sorted((r["level"][measure], r["preset"]) for r in reports)
            print(
                f"\nlevel at rest, {measure:7s}: spread {levels[-1][0] - levels[0][0]:4.1f} dB  "
                f"median {levels[len(levels) // 2][0]:6.1f}  quietest {levels[0][0]:6.1f} {levels[0][1]}  "
                f"loudest {levels[-1][0]:6.1f} {levels[-1][1]}",
                end="",
            )
        print()
    print(f"\n{len(reports) - failed} of {len(reports)} presets pass")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
