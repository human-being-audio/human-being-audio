"""Reconstruct CSV from complete traces without executing plug-ins. See README.md for units."""

import argparse
import csv
import gzip
import json
from pathlib import Path
from statistics import median
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from research.performance.metrics import PROCESS_COUNTERS  # noqa: E402  # standalone CLI bootstrap
from research.performance.run import CANDIDATE, CONTROL, SCHEMA, validate  # noqa: E402  # standalone CLI bootstrap

STATE_FIELDS = ("state_child", "state_child_fnv64", "prime_blocks")


def state_fields(row):
    return {k: row[k] for k in STATE_FIELDS} if "state_child" in row else {}


def traces(directory):
    manifest = json.loads((directory / "manifest.json").read_text(encoding="utf-8"))
    expected = {
        (r, s, b) for r in range(1, manifest["repeats"] + 1) for s in manifest["cases"] for b in manifest["blocks"]
    }
    order = list(map(tuple, manifest["order"]))
    if manifest["schema"] != SCHEMA or not expected or len(order) != len(expected) or set(order) != expected:
        raise ValueError("Check the protocol version and full repetition matrix in manifest.json")
    children = [case.get("state_child") for slug, case in manifest["cases"].items() if slug != CONTROL]
    if any(child != children[0] for child in children):
        raise ValueError("Every plug-in in a run must use the same state_child setting")
    for repeat, slug, block in order:
        path = directory / f"{repeat}-{slug}-{block}.json.gz"
        with gzip.open(path, "rt", encoding="utf-8") as stream:
            raw = json.load(stream)
        case = manifest["cases"][slug]
        stats = validate(raw, dict(case, repeat=repeat, slug=slug), manifest["rate"], block, manifest["seconds"])
        yield raw, stats, case.get("sha256", "")


def trial(raw, stats, sha):
    fields = (
        "slug",
        "version",
        "preset",
        "program",
        "quality",
        "role",
        "rate",
        "block",
        "repeat",
        "started",
        "load1",
        "settle_ms",
        "warmup_blocks",
        "latency_frames",
        "rms",
        "peak",
        "output_fnv64",
    )
    row = {key: raw.get(key, "") for key in fields}
    memory = raw["memory"]
    prepared = (memory["prepared"]["footprint_bytes"] - memory["before"]["footprint_bytes"]) / (1 << 20)
    return dict(row, **stats, prepared_mib=prepared, binary_sha256=sha, **state_fields(raw))


def aggregate(rows):
    # A run is a replicate. Pool counts, but give each run one vote on the typical cost.
    groups = {}
    for row in rows:
        groups.setdefault((row["slug"], row["block"]), []).append(row)
    for key in sorted(groups):
        group = groups[key]
        result = {}
        for field in (
            "slug",
            "version",
            "preset",
            "program",
            "quality",
            "role",
            "rate",
            "block",
            "latency_frames",
            *STATE_FIELDS,
        ):
            values = {r.get(field) for r in group}
            if len(values) != 1:
                raise ValueError(f"{key} changed {field} across trials")
            if field in group[0]:
                result[field] = values.pop()
        result["runs"] = len(group)
        result["outputs"] = len({r["output_fnv64"] for r in group})
        for field in ("n", "overruns", "cpu_overruns", "late_finishes"):
            result[field] = sum(r[field] for r in group)
        for field in (
            "cpu_pct",
            "process_pct",
            "wall_pct",
            "p50_pct",
            "p95_pct",
            "p99_pct",
            "p999_pct",
            "p99_cpu_pct",
            "footprint_mib",
            "growth_mib",
            "rss_mib",
        ):
            result[field] = median(r[field] for r in group)
        for field in ("max_pct", "max_cpu_pct", "peak_mib"):
            result[field] = max(r[field] for r in group)
        for field in PROCESS_COUNTERS:
            if all(field in r for r in group):
                result[field] = median(r[field] for r in group)
        result["min_run_cpu_pct"] = min(r["cpu_pct"] for r in group)
        result["max_run_cpu_pct"] = max(r["cpu_pct"] for r in group)
        yield result


def overruns(raw):
    budget = raw["block"] * 1e9 / raw["rate"]
    for index, (wall, cpu, late, events) in enumerate(raw["blocks"]):
        if max(wall, cpu) > budget:
            yield dict(
                slug=raw["slug"],
                block=raw["block"],
                repeat=raw["repeat"],
                index=index,
                frame=(raw["warmup_blocks"] + index) * raw["block"],
                wall_ns=wall,
                cpu_ns=cpu,
                start_lateness_ns=late,
                budget_ns=budget,
                midi_events=events,
                **state_fields(raw),
            )


def hop_cost(raw, hop):
    """Test a proposed hop period, measured from the first priming block."""
    block = raw["block"]
    if hop <= block or hop % block:
        raise ValueError("Use a hop larger than and divisible by each block size")
    stride = hop // block
    first = raw["warmup_blocks"] + raw.get("prime_blocks", 1)
    on, off = [], []
    for i, (_, cpu, _, _) in enumerate(raw["blocks"]):
        (on if (first + i + 1) % stride == 0 else off).append(cpu)
    if not on or not off:
        raise ValueError("Measure at least one whole hop")
    return dict(
        slug=raw["slug"],
        block=block,
        repeat=raw["repeat"],
        hop=hop,
        on_count=len(on),
        other_count=len(off),
        on_median_us=median(on) / 1000,
        other_median_us=median(off) / 1000,
        on_max_us=max(on) / 1000,
        other_max_us=max(off) / 1000,
        **state_fields(raw),
    )


def pairs(rows):
    """One row per adjacent A/B pair, with positive savings for a cheaper candidate."""
    pending = None
    signals = {}
    for row in rows:
        if pending is None:
            if row["slug"] != CONTROL:
                pending = row
            continue
        reverse = pending["slug"].endswith(CANDIDATE)
        a, b = (row, pending) if reverse else (pending, row)
        pending = None
        key = (a["slug"], a["block"])
        if b["slug"] != a["slug"] + CANDIDATE or a["repeat"] != b["repeat"] or a["block"] != b["block"]:
            raise ValueError("Expected adjacent reference and candidate trials of the same case")
        for field in (
            "program",
            "preset",
            "role",
            "rate",
            "quality",
            "latency_frames",
            "output_fnv64",
            "rms",
            "peak",
            *STATE_FIELDS,
        ):
            value = a.get(field)
            if value != b.get(field) or signals.setdefault((key, field), value) != value:
                raise ValueError(f"{key} changed {field}. Check the individual trials before comparing costs.")
        result = dict(
            slug=a["slug"], block=a["block"], repeat=a["repeat"], order="BA" if reverse else "AB", **state_fields(a)
        )
        for field in ("cpu_pct", "p99_cpu_pct", "on_median_us", "other_median_us", *PROCESS_COUNTERS):
            if field in a and field in b:
                name = field.removesuffix("_pct").removesuffix("_us")
                result[name + "_saved_pct"] = 100 * (1 - b[field] / a[field]) if a[field] else ""
        result["footprint_saved_mib"] = a["footprint_mib"] - b["footprint_mib"]
        yield result
    if pending is not None:
        raise ValueError("Missing candidate. Measure both builds with --candidate-dir")


def report(directory, mode, hop=None):
    rows = []
    for raw, stats, sha in traces(directory):
        if mode == "pairs":
            row = trial(raw, stats, sha)
            if hop is not None:
                row.update(hop_cost(raw, hop))
            rows.append(row)
        elif hop is not None:
            rows.append(hop_cost(raw, hop))
        elif mode == "overruns":
            rows.extend(overruns(raw))
        else:
            rows.append(trial(raw, stats, sha))
    if mode == "summary" and hop is None:
        rows = list(aggregate(rows))
    if mode == "pairs":
        rows = list(pairs(rows))
    if rows:
        # A control may come first and has no state child.
        fields = dict.fromkeys(k for row in rows for k in row)
        writer = csv.DictWriter(sys.stdout, fields, lineterminator="\n")
        writer.writeheader()
        for row in rows:
            writer.writerow({k: round(v, 6) if isinstance(v, float) else v for k, v in row.items()})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--view", choices=("summary", "trials", "overruns", "pairs"), default="summary")
    parser.add_argument("--hop", type=int, help="Compare CPU on a proposed hop boundary (frames) with other blocks")
    args = parser.parse_args()
    if args.hop is not None and args.view not in ("summary", "pairs"):
        parser.error("Use --hop alone or with --view pairs")
    report(args.directory, args.view, args.hop)
