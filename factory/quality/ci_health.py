"""Measure the Studio checks pipeline from GitHub: lane timings, macOS queueing, flaky re-runs and Actions cache health.

The weekly CI-health task runs this, and so can anyone with the GitHub CLI signed in:

    python3 factory/quality/ci_health.py                       # markdown report for the last 7 days
    python3 factory/quality/ci_health.py --days 14 --json      # machine-readable (or --json-out FILE for both)
    python3 factory/quality/ci_health.py --previous last.json  # each product's test time against an earlier report
    python3 factory/quality/ci_health.py --delete-dead-caches  # also delete the caches the report lists as dead
    python3 factory/quality/ci_health.py --caches-only --delete-dead-caches  # just the sweep (native.yml, after main saves)

Only the dead caches are ever deleted: entries saved for a pull request that is no longer open (nothing else can restore
them), per-commit ccache entries that a newer entry of the same family on the same ref has superseded (restore-keys
picks the newest, so the older ones are never read again), and likewise older content-hashed entries (the npm, CPM,
pluginval, macOS ccache-tool and Ubuntu package caches, and each product's release ccache) once their inputs have
changed. Entries saved on a merge-queue
branch that GitHub has since deleted (it does once the entry merges or leaves the queue) can't be restored either; the
report counts them on a line of their own and nothing deletes them yet.
"""

from __future__ import annotations

import argparse
import json
import math
import re
import statistics
import subprocess
import sys
import time
from collections.abc import Collection, Iterable, Mapping, Sequence
from datetime import datetime, timedelta, timezone
from pathlib import Path
from typing import TypedDict

import native


class StepRecord(TypedDict, total=False):
    name: str
    started_at: str | None
    completed_at: str | None
    conclusion: str | None


class JobRecord(TypedDict, total=False):
    id: int
    name: str
    started_at: str | None
    completed_at: str | None
    created_at: str | None
    conclusion: str | None
    steps: Sequence[StepRecord] | None


class RunRecord(TypedDict, total=False):
    id: int
    event: str
    branch: str | None
    jobs: Sequence[JobRecord]
    attempt: int
    conclusion: str | None


class AnnotationRecord(TypedDict, total=False):
    title: str | None
    message: str | None
    annotation_level: str | None


class AnnotatedJob(TypedDict):
    name: str
    annotations: Sequence[AnnotationRecord]


class CacheRecord(TypedDict):
    id: int
    key: str
    ref: str
    created_at: str
    last_accessed_at: str
    size_in_bytes: int


class LaneStats(TypedDict):
    n: int
    p50: float
    p90: float
    max: float


class MacosQueueStats(TypedDict):
    jobs: int
    over_1_min: int
    p90: float
    max: float


class MacosRanking(TypedDict):
    medians: dict[str, float]
    suggested: list[str]
    current: list[str]
    unranked: list[str]
    drift: bool


class RunSummary(TypedDict):
    id: int
    event: str
    branch: str
    full: bool
    wall: float
    runner_minutes: float


class RunsSummary(TypedDict):
    runs: list[RunSummary]
    lanes: dict[str, LaneStats]
    macos_queue: MacosQueueStats
    macos_ranking: MacosRanking


class CcacheLaneStats(TypedDict):
    jobs: int
    p50: float
    lowest: float
    lowest_job: str


class TestTimeRow(TypedDict):
    runs: int
    tests: int
    real: float
    slowest: float
    slowest_test: str
    change_pct: float | None
    rose: bool


class AllowanceSlackRow(TypedDict):
    product: str
    test: str
    allowance: int
    measured: float | None
    lane: str | None
    ratio: float | None
    slack: bool


class DeadCacheSummary(TypedDict):
    id: int
    key: str
    ref: str
    mb: int
    why: str


class QueueGoneSummary(TypedDict):
    count: int
    mb: int


class CacheSummary(TypedDict):
    count: int
    total_mb: int
    quota_pct: int
    by_ref_mb: dict[str, int]
    largest: list[tuple[str, int]]
    dead: list[DeadCacheSummary]
    dead_mb: int
    queue_gone: QueueGoneSummary | None


class FlakyRun(TypedDict):
    run: int
    branch: str
    failed_then_passed: list[str]


class _HealthReportOptional(TypedDict, total=False):
    repo: str
    tests: Mapping[str, Mapping[str, TestTimeRow]] | None
    allowances: Sequence[AllowanceSlackRow]
    apt_steps: Mapping[str, LaneStats] | None
    deleted: int | None


class HealthReport(_HealthReportOptional):
    days: int
    generated: str
    runs: Sequence[RunSummary]
    lanes: Mapping[str, LaneStats]
    macos_queue: MacosQueueStats
    macos_ranking: MacosRanking
    flaky: Sequence[FlakyRun]
    ccache: Mapping[str, CcacheLaneStats]
    caches: CacheSummary


WORKFLOW = "native.yml"
CACHE_QUOTA = 10 * 1024**3
PR_REF = re.compile(r"^refs/pull/(\d+)/merge$")
QUEUE_REF = re.compile(r"^refs/heads/gh-readonly-queue/")
PER_COMMIT = re.compile(r"^(?P<family>ccache-.+)-[0-9a-f]{40}$")
# Keys named by a hash of their inputs (hashFiles, setup-node's hash of the lockfile, or apt-install.sh --cache-key).
# A newer entry of a family on the same ref was saved from newer inputs: setup-node and the pluginval, clap-validator,
# ccache-tool and Ubuntu package steps have no restore keys, and the CPM cache's restore key is its family, which picks
# the newest. A build of an older tree on main (the nightly bundle, a pinned release) saves an entry newer than the one
# main's own builds still restore by its exact key, so dead_caches keeps an entry restored since. A branch that predates
# a change fills the cache again. A family is everything before the hash, so another OS, architecture or runner image
# is another family, except for the Ubuntu packages, whose hash holds the image's version, and a product's release
# ccache, whose compiler and SDK ("Apple clang version ...") are one more input: an Xcode the runners have left never
# reads its entry again.
CONTENT_HASHED = re.compile(
    r"^(?P<family>node-cache-.+-|cpm-plugin-v3-[^-]+-|cpm-aax-[a-z]+-|pluginval-[^-]+-|clap-validator-[^-]+-|"
    r"macos-ccache-tool-.+-|apt-[^-]+-[a-z]+-|vcpkg-afterbar-win64-|"
    r"ccache-universal-release-v1-[a-z0-9-]+-(?=Apple ))(?:Apple .+-)?"
    r"[0-9a-f]{64}(?:-(?:[0-9a-f]{64}|stock))?$"
)
AGGREGATOR = "Studio PR checks"  # Fails whenever any lane fails, so it never says which test flaked.
LANES = ("ubuntu", "windows", "macos", "rtsan", "livecut-macos", "livecut-windows")
# Every job that compiles prints its ccache hit rate as a notice (ci_summary.py). Reading them costs one API call per
# job, so only the newest runs are sampled.
CCACHE_RUNS = 3
CCACHE_NOTICE = re.compile(r"^(\d+) of (\d+) compilations came from the cache")
# Every test step prints its product's test count and times as a notice (ci_summary.py), and the RealtimeSanitizer job
# its batch's as one notice, a line each. The table compares merge-queue runs, which test at full depth; main's build
# only refreshes its caches once the queue has passed its range (native.py passed_by_queue). A queue run leaves out the
# Linux lanes its pull request passed on the same tree (native.py without_passed_lanes), so the sample is of runs that
# tested on Ubuntu.
TEST_RUNS = 3
TESTS_NOTICE = re.compile(
    r"^(?P<product>[^:\n]+): tests=(?P<tests>\d+) cpu=(?P<cpu>[\d.]+) real=(?P<real>[\d.]+) "
    r"slowest=(?P<slowest>[\d.]+) (?P<name>[^\n]*)$",
    re.M,
)
ALLOWANCE_NOTICE = re.compile(r"^(?P<product>[^:\n]+): allowance=(?P<took>[\d.]+) (?P<name>[^\n]*)$", re.M)
TEST_RISE_PCT = 20
ALLOWANCE_SLACK_RATIO = 3.0
ALLOWANCE_FILE = native.ROOT / native.TEST_ALLOWANCE
# The steps that install a Linux job's Ubuntu packages through .github/actions/apt-packages.
APT_STEPS = ("Install build dependencies", "Install LLVM and engine build dependencies", "Install toolchain")


UNSAFE = re.compile(r"[^A-Za-z0-9._/@()· :+-]")


def safe(text: object, limit: int = 100) -> str:
    """Branch names, job names and cache keys can come from anyone's pull request (this repository is public), and an
    unattended agent reads this report. Keep only plain identifier characters so none of it can read as instructions."""
    return UNSAFE.sub("?", str(text))[:limit]


def _parse_iso(text: str) -> datetime:
    return datetime.fromisoformat(text.replace("Z", "+00:00"))


def parse_time(text: str | None) -> datetime | None:
    return _parse_iso(text) if text else None


def minutes(start: datetime, end: datetime) -> float:
    return (end - start).total_seconds() / 60


def percentile(values: Iterable[float], q: float) -> float:
    """Nearest-rank percentile, so p90 of a small sample is a value that actually occurred."""
    ordered = sorted(values)
    return ordered[max(0, math.ceil(q * len(ordered)) - 1)]


def lane(job_name: str) -> str:
    if job_name.startswith("livecut /"):
        return "livecut-macos" if "macOS" in job_name else "livecut-windows"
    if "Shared C++ modules" in job_name:
        return job_name
    for marker, name in (
        ("macOS plugin", "macos"),
        ("RealtimeSanitizer", "rtsan"),
        ("Windows", "windows"),
        ("Ubuntu", "ubuntu"),
    ):
        if marker in job_name:
            return name
    return job_name


def macos_product(job_name: str) -> str:
    """'macos (tract-form) / tract-form · macOS plugin' -> 'tract-form'."""
    return job_name.split(" · ")[0].split(" / ")[-1]


# The step a lane's batch job runs for each of its products: "<product> · <suffix>".
PRODUCT_STEP = {
    "macos": " · macOS",
    "ubuntu": " · Ubuntu x64",
    "rtsan": " · RealtimeSanitizer",
    "windows": " · Windows x64",
}


def builds(job: JobRecord) -> list[tuple[str, float]]:
    """(product, minutes) for each product a job built: each product's own step of a batch, or else the whole job, as
    a lane's job was when it built one product."""
    job_name = job.get("name", "")
    suffix = PRODUCT_STEP.get(lane(job_name))
    step_builds: list[tuple[str, float]] = []
    if suffix:
        for step in job.get("steps") or []:
            step_name = step.get("name", "")
            step_start = step.get("started_at")
            step_end = step.get("completed_at")
            if (
                step_name.endswith(suffix)
                and step.get("conclusion") in ("success", "failure")
                and step_start
                and step_end
            ):
                step_builds.append(
                    (step_name.removesuffix(suffix), minutes(_parse_iso(step_start), _parse_iso(step_end)))
                )
    if step_builds:
        return step_builds
    job_start = job.get("started_at")
    job_end = job.get("completed_at")
    assert job_start is not None and job_end is not None
    return [(macos_product(job_name), minutes(_parse_iso(job_start), _parse_iso(job_end)))]


def summarize_runs(runs: Sequence[RunRecord], products: Collection[str]) -> RunsSummary:
    """runs: [{"id", "event", "branch", "jobs": [GitHub job objects]}] for completed runs, oldest first."""
    lane_minutes: dict[str, list[float]] = {}
    mac_minutes: dict[str, list[float]] = {}
    waits: list[float] = []
    summaries: list[RunSummary] = []
    for run in runs:
        jobs: list[tuple[JobRecord, datetime, datetime]] = []
        for j in run.get("jobs", ()):
            j_start = j.get("started_at")
            j_end = j.get("completed_at")
            if j_start and j_end and j.get("conclusion") != "skipped":
                jobs.append((j, _parse_iso(j_start), _parse_iso(j_end)))
        if not jobs:
            continue
        built = {
            name: [build for j, _, _ in jobs if lane(j.get("name", "")) == name for build in builds(j)]
            for name in ("ubuntu", "macos")
        }
        # A full run builds (nearly) every product; 80 % tolerates a product added mid-window.
        full = len(built["ubuntu"]) >= 0.8 * len(products)
        # Rank only runs that cover nearly the entire catalogue on macOS.
        if len(built["macos"]) >= 0.8 * len(products):
            for product, took in built["macos"]:
                mac_minutes.setdefault(product, []).append(took)
        for job, j_start_dt, _ in jobs:
            name = job.get("name", "")
            # A lane's minutes are its products', so a batch of eight reads as eight builds, not one long one.
            lane_minutes.setdefault(lane(name), []).extend(took for _, took in builds(job))
            created = job.get("created_at")
            if lane(name) in ("macos", "livecut-macos") and created:
                waits.append(minutes(_parse_iso(created), j_start_dt))
        start = min(j_start_dt for _, j_start_dt, _ in jobs)
        end = max(j_end_dt for _, _, j_end_dt in jobs)
        summaries.append(
            {
                "id": run["id"],
                "event": safe(run["event"]),
                "branch": safe(run["branch"]),
                "full": full,
                "wall": round(minutes(start, end), 1),
                "runner_minutes": round(sum(minutes(j_start_dt, j_end_dt) for _, j_start_dt, j_end_dt in jobs), 1),
            }
        )
    stats: dict[str, LaneStats] = {
        name: {
            "n": len(v),
            "p50": round(statistics.median(v), 1),
            "p90": round(percentile(v, 0.9), 1),
            "max": round(max(v), 1),
        }
        for name, v in lane_minutes.items()
        if name in LANES
    }
    queue: MacosQueueStats = {
        "jobs": len(waits),
        "over_1_min": sum(w > 1 for w in waits),
        "p90": round(percentile(waits, 0.9), 1) if waits else 0.0,
        "max": round(max(waits), 1) if waits else 0.0,
    }
    # Only catalogue products can be ranked: a pull request's own workflow file can name jobs anything.
    known = {p: v for p, v in mac_minutes.items() if p in products}
    return {
        "runs": summaries,
        "lanes": stats,
        "macos_queue": queue,
        "macos_ranking": ranking(known, native.MACOS_LONGEST_FIRST),
    }


def step_seconds(runs: Sequence[RunRecord], names: Collection[str] = APT_STEPS) -> dict[str, LaneStats]:
    """Each named step's seconds over every run's jobs where it succeeded: its count, median, p90 and max."""
    took: dict[str, list[float]] = {}
    for run in runs:
        for job in run.get("jobs", ()):
            for step in job.get("steps") or []:
                step_name = step.get("name")
                step_start = step.get("started_at")
                step_end = step.get("completed_at")
                if step_name in names and step.get("conclusion") == "success" and step_start and step_end:
                    assert step_name is not None
                    took.setdefault(step_name, []).append(
                        (_parse_iso(step_end) - _parse_iso(step_start)).total_seconds()
                    )
    return {
        name: {
            "n": len(v),
            "p50": round(statistics.median(v), 1),
            "p90": round(percentile(v, 0.9), 1),
            "max": round(max(v), 1),
        }
        for name, v in sorted(took.items())
    }


def ranking(mac_minutes: Mapping[str, Sequence[float]], current: Sequence[str], min_samples: int = 3) -> MacosRanking:
    """Median full-run macOS minutes per product, longest first, and whether that disagrees with the top five of
    MACOS_LONGEST_FIRST. Products with fewer than `min_samples` full runs are left out."""
    measured = {p: statistics.median(v) for p, v in mac_minutes.items() if len(v) >= min_samples}
    suggested = sorted(measured, key=lambda p: -measured[p])
    ranked = [p for p in current if p in measured]
    return {
        "medians": {p: round(measured[p], 1) for p in suggested},
        "suggested": suggested,
        "current": list(current),
        "unranked": sorted(set(mac_minutes) - set(current)),
        "drift": bool(suggested) and set(suggested[:5]) != set(ranked[:5]),
    }


def ccache_rates(jobs: Sequence[AnnotatedJob]) -> dict[str, CcacheLaneStats]:
    """Hit rates per lane from jobs' ccache notices: jobs are {"name", "annotations"}, annotations as GitHub's API
    returns them. A job without a notice compiled nothing through ccache, or ran before the notices existed."""
    rates: dict[str, list[tuple[float, str]]] = {}
    for job in jobs:
        for note in job["annotations"]:
            match = CCACHE_NOTICE.match(note.get("message") or "")
            if note.get("title") == "ccache" and note.get("annotation_level") == "notice" and match:
                hits, lookups = int(match.group(1)), int(match.group(2))
                if lookups:
                    rates.setdefault(safe(lane(job["name"])), []).append((100 * hits / lookups, safe(job["name"])))
    return {
        name: {
            "jobs": len(v),
            "p50": round(statistics.median(r for r, _ in v), 1),
            "lowest": round(min(v)[0], 1),
            "lowest_job": min(v)[1],
        }
        for name, v in sorted(rates.items())
    }


def tested_runs(runs: Sequence[RunRecord]) -> list[RunRecord]:
    """The newest TEST_RUNS merge-queue runs that tested on Ubuntu."""

    def on_ubuntu(run: RunRecord) -> bool:
        return any(
            lane(j.get("name", "")) == "ubuntu" and j.get("conclusion") != "skipped" for j in run.get("jobs", ())
        )

    return [r for r in runs if r.get("event") == "merge_group" and on_ubuntu(r)][-TEST_RUNS:]


def test_times(
    jobs: Sequence[AnnotatedJob],
    previous: Mapping[str, Mapping[str, Mapping[str, object]]] | None = None,
) -> dict[str, dict[str, TestTimeRow]]:
    """Each lane's products' test time from the `tests` notices of merge-queue runs: jobs are {"name", "annotations"}, as
    for ccache_rates. Per product: its median real time, its slowest test at its slowest, and the change in real time
    against `previous`, an earlier report's "tests", flagged when it rose by more than TEST_RISE_PCT."""
    found: dict[str, dict[str, list[re.Match[str]]]] = {}
    for job in jobs:
        for note in job["annotations"]:
            if note.get("title") != "tests" or note.get("annotation_level") != "notice":
                continue
            for match in TESTS_NOTICE.finditer(note.get("message") or ""):
                found.setdefault(safe(lane(job["name"])), {}).setdefault(safe(match["product"], 40), []).append(match)
    table: dict[str, dict[str, TestTimeRow]] = {}
    for lane_name, products in sorted(found.items()):
        for product, notes in sorted(products.items()):
            real = statistics.median(float(n["real"]) for n in notes)
            worst = max(notes, key=lambda n: float(n["slowest"]))
            before_raw = (((previous or {}).get(lane_name) or {}).get(product) or {}).get("real")
            before = float(before_raw) if isinstance(before_raw, (int, float)) else None
            change = round(100 * (real - before) / before, 1) if before else None
            table.setdefault(lane_name, {})[product] = {
                "runs": len(notes),
                "tests": int(notes[-1]["tests"]),
                "real": round(real, 1),
                "slowest": float(worst["slowest"]),
                "slowest_test": safe(worst["name"].strip(), 80),
                "change_pct": change,
                "rose": change is not None and change > TEST_RISE_PCT,
            }
    return table


def change_cell(row: TestTimeRow) -> str:
    change_pct = row["change_pct"]
    if change_pct is None:
        return ""
    return f"{change_pct:+.1f} %" + (" **rose**" if row["rose"] else "")


def test_lines(tests: Mapping[str, Mapping[str, TestTimeRow]] | None) -> list[str]:
    """The report's test table: what rose, then each lane's products."""
    if not tests:
        return ["No tests notices from merge-queue runs."]
    rose = [
        f"{name} {product} {row['change_pct']:+.1f} %"
        for name, rows in tests.items()
        for product, row in rows.items()
        if row["rose"] and row["change_pct"] is not None
    ]
    compared = any(row["change_pct"] is not None for rows in tests.values() for row in rows.values())
    out: list[str] = [
        f"Rose over {TEST_RISE_PCT} %: " + ", ".join(rose) + "."
        if rose
        else f"No product's test time rose over {TEST_RISE_PCT} %."
        if compared
        else "No earlier report to compare with (--previous)."
    ]
    for name, rows in tests.items():
        out += [
            "",
            f"### {name}",
            "",
            "| Product | Tests | Real s | Slowest s | Slowest test | Change |",
            "|---|--:|--:|--:|---|--:|",
        ]
        out += [
            f"| {product} | {row['tests']} | {row['real']} | {row['slowest']} | {row['slowest_test']} | "
            f"{change_cell(row)} |"
            for product, row in rows.items()
        ]
    return out


def load_allowances(path: str | Path = ALLOWANCE_FILE) -> list[native.AllowanceRow]:
    """Entries of cmake/test-budget/allowance.json, or [] when the file is absent (e.g. --caches-only sparse checkout)."""
    try:
        data: object = json.loads(Path(path).read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return []
    if not isinstance(data, dict) or not isinstance(data.get("allowance"), list):
        return []
    return [
        {
            "product": entry["product"],
            "test": entry["test"],
            "seconds": entry["seconds"],
            "reason": entry["reason"],
        }
        for entry in data["allowance"]
        if isinstance(entry, dict)
        and isinstance(entry.get("product"), str)
        and isinstance(entry.get("test"), str)
        and isinstance(entry.get("seconds"), int)
        and isinstance(entry.get("reason"), str)
    ]


def allowance_slack(
    jobs: Sequence[AnnotatedJob],
    allowances: Sequence[native.AllowanceRow],
    threshold: float = ALLOWANCE_SLACK_RATIO,
) -> list[AllowanceSlackRow]:
    """Compare each entry in `allowances` against its slowest measured run in `jobs`' `tests` notices (matching both
    explicit `allowance=` lines and a product's `slowest=` test). Flags any entry with allowance >= threshold * measured."""
    measured: dict[tuple[str, str], tuple[float, str]] = {}
    for job in jobs:
        job_lane = safe(lane(job["name"]))
        for note in job["annotations"]:
            if note.get("title") != "tests" or note.get("annotation_level") != "notice":
                continue
            message = note.get("message") or ""
            for match in ALLOWANCE_NOTICE.finditer(message):
                key = (match["product"].strip(), match["name"].strip())
                took = float(match["took"])
                if key not in measured or took > measured[key][0]:
                    measured[key] = (took, job_lane)
            for match in TESTS_NOTICE.finditer(message):
                key = (match["product"].strip(), match["name"].strip())
                took = float(match["slowest"])
                if key not in measured or took > measured[key][0]:
                    measured[key] = (took, job_lane)
    rows: list[AllowanceSlackRow] = []
    for entry in allowances:
        product = entry["product"]
        test = entry["test"]
        seconds = entry["seconds"]
        hit = measured.get((product, test))
        if hit is not None:
            raw_took, slowest_lane = hit
            took_val: float | None = round(raw_took, 1)
            lane_val: str | None = slowest_lane
            ratio: float | None = round(seconds / raw_took, 1) if raw_took > 0 else None
            slack = raw_took <= 0 or seconds / raw_took >= threshold
        else:
            took_val = None
            lane_val = None
            ratio = None
            slack = False
        rows.append(
            {
                "product": safe(product, 40),
                "test": safe(test, 80),
                "allowance": seconds,
                "measured": took_val,
                "lane": lane_val,
                "ratio": ratio,
                "slack": slack,
            }
        )
    return rows


def allowance_lines(rows: Sequence[AllowanceSlackRow], threshold: float = ALLOWANCE_SLACK_RATIO) -> list[str]:
    """The report's test-budget allowance table, flagging entries at or above `threshold` times their measured time."""
    if not rows:
        return ["No test budget allowances configured."]
    flagged = [f"{r['product']} ({r['allowance']} s vs {r['measured']} s, {r['ratio']}x)" for r in rows if r["slack"]]
    seen = any(r["measured"] is not None for r in rows)
    header = (
        f"Over {threshold:g}x slack: " + ", ".join(flagged) + "."
        if flagged
        else f"No allowance at or above {threshold:g}x its measured time."
        if seen
        else "No measured allowance times from merge-queue runs."
    )
    out = [
        header,
        "",
        "| Product | Allowance s | Measured s | Slowest lane | Ratio | Test |",
        "|---|--:|--:|---|--:|---|",
    ]
    for r in rows:
        measured = f"{r['measured']}" if r["measured"] is not None else "—"
        lane_cell = r["lane"] or "—"
        ratio = f"{r['ratio']}x" + (" **slack**" if r["slack"] else "") if r["ratio"] is not None else "—"
        out.append(f"| {r['product']} | {r['allowance']} | {measured} | {lane_cell} | {ratio} | {r['test']} |")
    return out


def dead_caches(caches: Sequence[CacheRecord], open_prs: Collection[int]) -> list[tuple[CacheRecord, str]]:
    """The cache entries nothing will restore again, each with the reason. The sweep follows main's builds, so an entry
    they still use was restored after the one that seems to supersede it was saved."""
    dead: list[tuple[CacheRecord, str]] = []
    newest: dict[tuple[str, str], list[CacheRecord]] = {}
    for cache in caches:
        pr = PR_REF.match(cache["ref"])
        if pr and int(pr.group(1)) not in open_prs:
            dead.append((cache, f"PR #{pr.group(1)} is closed"))  # group(1) is digits only
            continue
        keyed = PER_COMMIT.match(cache["key"]) or CONTENT_HASHED.match(cache["key"])
        if keyed:
            slot = (cache["ref"], keyed.group("family"))
            newest.setdefault(slot, []).append(cache)
    for (ref, family), entries in newest.items():
        entries.sort(key=lambda c: c["created_at"], reverse=True)
        dead += [
            (c, f"superseded by a newer {safe(family)} entry on {safe(ref)}")
            for c in entries[1:]
            if c["last_accessed_at"] <= entries[0]["created_at"]
        ]
    return dead


def gone_queue_caches(
    caches: Sequence[CacheRecord],
    queue_refs: Collection[str] | None,
    dead: Sequence[tuple[CacheRecord, str]] = (),
) -> list[CacheRecord] | None:
    """The entries saved on a merge-queue branch that no longer exists, other than those already dead. Each queue entry
    builds on a branch of its own, so no later run asks for them. None when the queue's branches could not be read."""
    if queue_refs is None:
        return None
    counted = {c["id"] for c, _ in dead}
    return [c for c in caches if QUEUE_REF.match(c["ref"]) and c["ref"] not in queue_refs and c["id"] not in counted]


def gone_line(gone: QueueGoneSummary | None) -> str:
    if gone is None:
        return "Left on deleted merge-queue branches: unknown, the queue's branches could not be read."
    return f"Left on deleted merge-queue branches: {gone['count']} entries, {gone['mb']} MB (counted, not deleted)."


def summarize_caches(
    caches: Sequence[CacheRecord],
    dead: Sequence[tuple[CacheRecord, str]],
    gone: Sequence[CacheRecord] | None = (),
) -> CacheSummary:
    by_ref: dict[str, int] = {}
    for cache in caches:
        kind = (
            "main" if cache["ref"] == "refs/heads/main" else "pull request" if PR_REF.match(cache["ref"]) else "other"
        )
        by_ref[kind] = by_ref.get(kind, 0) + cache["size_in_bytes"]
    total = sum(c["size_in_bytes"] for c in caches)
    return {
        "count": len(caches),
        "total_mb": round(total / 2**20),
        "quota_pct": round(100 * total / CACHE_QUOTA),
        "by_ref_mb": {k: round(v / 2**20) for k, v in by_ref.items()},
        "largest": [
            (safe(c["key"]), round(c["size_in_bytes"] / 2**20))
            for c in sorted(caches, key=lambda c: -c["size_in_bytes"])[:5]
        ],
        "dead": [
            {
                "id": c["id"],
                "key": safe(c["key"]),
                "ref": safe(c["ref"]),
                "mb": round(c["size_in_bytes"] / 2**20),
                "why": why,
            }
            for c, why in dead
        ],
        "dead_mb": round(sum(c["size_in_bytes"] for c, _ in dead) / 2**20),
        "queue_gone": None
        if gone is None
        else {"count": len(gone), "mb": round(sum(c["size_in_bytes"] for c in gone) / 2**20)},
    }


class NotFoundError(RuntimeError):
    """GitHub answered 404 to a call that takes that as final."""


def gh(*args: str, attempts: int = 4, retry_not_found: bool = True) -> str:
    """Run gh, retrying GitHub's intermittent 5xx and rate-limit failures with backoff."""
    if attempts < 1:
        raise ValueError(f"attempts must be at least 1, got {attempts}")
    last_stderr = ""
    for attempt in range(attempts):
        result = subprocess.run(["gh", *args], check=False, capture_output=True, text=True)
        if result.returncode == 0:
            return result.stdout
        last_stderr = result.stderr.strip()
        if not retry_not_found and last_stderr.endswith("(HTTP 404)"):
            raise NotFoundError(f"gh {' '.join(args)} failed: {last_stderr}")
        if attempt + 1 < attempts:
            time.sleep(2 ** (attempt + 1))
    raise RuntimeError(f"gh {' '.join(args)} failed: {last_stderr}")


def gh_lines(*args: str) -> list[dict[str, object]]:
    out: list[dict[str, object]] = []
    for line in gh(*args).splitlines():
        if not line.strip():
            continue
        parsed: object = json.loads(line)
        if isinstance(parsed, dict):
            out.append(parsed)
    return out


def _opt_str(raw: Mapping[str, object], key: str) -> str | None:
    value = raw.get(key)
    return value if isinstance(value, str) else None


def _opt_int(raw: Mapping[str, object], key: str) -> int:
    value = raw.get(key)
    return value if isinstance(value, int) and not isinstance(value, bool) else 0


def _as_cache(raw: Mapping[str, object]) -> CacheRecord:
    return {
        "id": _opt_int(raw, "id"),
        "key": str(raw.get("key", "")),
        "ref": str(raw.get("ref", "")),
        "created_at": str(raw.get("created_at", "")),
        "last_accessed_at": str(raw.get("last_accessed_at", "")),
        "size_in_bytes": _opt_int(raw, "size_in_bytes"),
    }


def _as_job(raw: Mapping[str, object]) -> JobRecord:
    steps_raw = raw.get("steps")
    steps: list[StepRecord] | None = None
    if isinstance(steps_raw, list):
        steps = [
            {
                "name": str(s.get("name", "")),
                "started_at": _opt_str(s, "started_at"),
                "completed_at": _opt_str(s, "completed_at"),
                "conclusion": _opt_str(s, "conclusion"),
            }
            for s in steps_raw
            if isinstance(s, dict)
        ]
    return {
        "id": _opt_int(raw, "id"),
        "name": str(raw.get("name", "")),
        "started_at": _opt_str(raw, "started_at"),
        "completed_at": _opt_str(raw, "completed_at"),
        "created_at": _opt_str(raw, "created_at"),
        "conclusion": _opt_str(raw, "conclusion"),
        "steps": steps,
    }


def _as_annotation(raw: Mapping[str, object]) -> AnnotationRecord:
    return {
        "title": _opt_str(raw, "title"),
        "message": _opt_str(raw, "message"),
        "annotation_level": _opt_str(raw, "annotation_level"),
    }


def collect(
    repo: str, days: int
) -> tuple[
    list[RunRecord],
    list[FlakyRun],
    list[AnnotatedJob],
    list[AnnotatedJob],
    list[CacheRecord],
    set[int],
    set[str] | None,
]:
    since = (datetime.now(timezone.utc) - timedelta(days=days)).date().isoformat()
    listed = gh_lines(
        "api",
        "-X",
        "GET",
        f"repos/{repo}/actions/workflows/{WORKFLOW}/runs",
        "-f",
        f"created=>={since}",
        "-f",
        "per_page=100",
        "--paginate",
        "--jq",
        ".workflow_runs[]",
    )
    # Runs from forks carry the fork's own workflow file and branch name: leave them out of every statistic.
    finished = [
        r
        for r in listed
        if r.get("status") == "completed"
        and r.get("conclusion") in ("success", "failure")
        and isinstance(head_repo := r.get("head_repository"), dict)
        and head_repo.get("full_name") == repo
    ]
    runs: list[RunRecord] = []
    for r in sorted(finished, key=lambda r: str(r.get("created_at", ""))):
        run_id = r["id"]
        assert isinstance(run_id, int)
        try:
            jobs = [
                _as_job(j)
                for j in gh_lines(
                    "api", f"repos/{repo}/actions/runs/{run_id}/jobs?per_page=100", "--paginate", "--jq", ".jobs[]"
                )
            ]
        except RuntimeError as error:
            print(f"warning: skipped run {run_id}: {error}", file=sys.stderr)
            continue
        attempt = r.get("run_attempt")
        runs.append(
            {
                "id": run_id,
                "event": str(r.get("event", "")),
                "branch": _opt_str(r, "head_branch"),
                "jobs": jobs,
                "attempt": attempt if isinstance(attempt, int) else 1,
                "conclusion": _opt_str(r, "conclusion"),
            }
        )
    flaky: list[FlakyRun] = []
    for r in runs:
        if r.get("attempt", 1) > 1 and r.get("conclusion") == "success":
            first = gh_lines(
                "api",
                f"repos/{repo}/actions/runs/{r['id']}/attempts/1/jobs?per_page=100",
                "--paginate",
                "--jq",
                ".jobs[]",
            )
            failed = sorted(
                safe(j.get("name", ""))
                for j in first
                if j.get("conclusion") == "failure" and j.get("name") != AGGREGATOR
            )
            if failed:
                flaky.append({"run": r["id"], "branch": safe(r.get("branch")), "failed_then_passed": failed})
    noted: dict[int, list[AnnotationRecord]] = {}

    def annotated(sample: Sequence[RunRecord]) -> list[AnnotatedJob]:
        jobs: list[AnnotatedJob] = []
        for job in (j for r in sample for j in r.get("jobs", ()) if j.get("conclusion") in ("success", "failure")):
            job_id = job["id"]
            if job_id not in noted:
                try:
                    noted[job_id] = [
                        _as_annotation(a)
                        for a in gh_lines(
                            "api", f"repos/{repo}/check-runs/{job_id}/annotations", "--paginate", "--jq", ".[]"
                        )
                    ]
                except RuntimeError as error:
                    print(f"warning: skipped the annotations of job {job_id}: {error}", file=sys.stderr)
                    continue
            jobs.append({"name": job.get("name", ""), "annotations": noted[job_id]})
        return jobs

    compiled = annotated(runs[-CCACHE_RUNS:])
    tested = annotated(tested_runs(runs))
    caches, open_prs, queue_refs = collect_caches(repo)
    return runs, flaky, compiled, tested, caches, open_prs, queue_refs


def collect_caches(repo: str) -> tuple[list[CacheRecord], set[int], set[str] | None]:
    caches = [
        _as_cache(c)
        for c in gh_lines("api", f"repos/{repo}/actions/caches?per_page=100", "--paginate", "--jq", ".actions_caches[]")
    ]
    raw_prs: object = json.loads(gh("pr", "list", "-R", repo, "--state", "open", "--limit", "500", "--json", "number"))
    open_prs: set[int] = {
        number
        for p in (raw_prs if isinstance(raw_prs, list) else ())
        if isinstance(p, dict) and isinstance(number := p.get("number"), int)
    }
    try:
        queue_refs: set[str] | None = {
            str(r["ref"])
            for r in gh_lines(
                "api", f"repos/{repo}/git/matching-refs/heads/gh-readonly-queue/", "--paginate", "--jq", ".[]"
            )
            if "ref" in r
        }
    except RuntimeError as error:
        print(f"warning: could not read the merge queue's branches: {error}", file=sys.stderr)
        queue_refs = None
    return caches, open_prs, queue_refs


def delete_cache(repo: str, cache: CacheRecord) -> bool:
    """Delete a cache; False when it was already gone, as GitHub or another sweep can remove it after it was listed."""
    try:
        gh("api", "-X", "DELETE", f"repos/{repo}/actions/caches/{cache['id']}", retry_not_found=False)
    except NotFoundError:
        return False
    return True


def markdown(report: HealthReport) -> str:
    out = [f"# Studio checks health: last {report['days']} days ({report['generated']})", ""]
    runs = report["runs"]
    full = [r for r in runs if r["full"]]
    out += [
        f"Completed runs: {len(runs)} ({len(full)} full). "
        + (
            f"Full-run wall time: p50 {statistics.median(r['wall'] for r in full):.1f} min, "
            f"max {max(r['wall'] for r in full):.1f} min."
            if full
            else "No full runs."
        ),
        "",
        "| Lane | Jobs | p50 min | p90 min | max min |",
        "|---|---|---|---|---|",
    ]
    out += [
        f"| {name} | {s['n']} | {s['p50']} | {s['p90']} | {s['max']} |" for name, s in sorted(report["lanes"].items())
    ]
    q = report["macos_queue"]
    out += [
        "",
        (
            f"macOS queueing: {q['over_1_min']} of {q['jobs']} macOS jobs waited over 1 min "
            f"(p90 {q['p90']} min, max {q['max']} min)."
        ),
        "",
    ]
    r = report["macos_ranking"]
    out += [
        "macOS medians, longest first: " + ", ".join(f"{p} {m}" for p, m in r["medians"].items()),
        f"MACOS_LONGEST_FIRST drift: {'YES' if r['drift'] else 'no'}"
        + (f"; unranked products: {', '.join(r['unranked'])}" if r["unranked"] else ""),
        "",
    ]
    out += (
        ["## Flaky re-runs", ""]
        + (
            [f"- run {f['run']} ({f['branch']}): {', '.join(f['failed_then_passed'])}" for f in report["flaky"]]
            or ["None."]
        )
        + [""]
    )
    out += [f"## ccache hit rates (newest {CCACHE_RUNS} runs)", ""]
    out += (
        ["| Lane | Jobs | p50 % | lowest % | lowest job |", "|---|---|---|---|---|"]
        + [
            f"| {name} | {s['jobs']} | {s['p50']} | {s['lowest']} | {s['lowest_job']} |"
            for name, s in report["ccache"].items()
        ]
        if report["ccache"]
        else ["No ccache notices."]
    ) + [""]
    out += [f"## Test time per product (newest {TEST_RUNS} merge-queue runs)", "", *test_lines(report.get("tests")), ""]
    if "allowances" in report:
        out += ["## Test budget allowances", "", *allowance_lines(report["allowances"]), ""]
    steps = report.get("apt_steps")
    out += (
        ["## Ubuntu package installs", ""]
        + (
            ["| Step | Runs | p50 s | p90 s | max s |", "|---|--:|--:|--:|--:|"]
            + [f"| {name} | {s['n']} | {s['p50']} | {s['p90']} | {s['max']} |" for name, s in steps.items()]
            if steps
            else ["No package install steps."]
        )
        + [""]
    )
    c = report["caches"]
    out += [
        "## Actions cache",
        "",
        f"{c['count']} entries, {c['total_mb']} MB ({c['quota_pct']} % of 10 GB). "
        f"By ref: " + ", ".join(f"{k} {v} MB" for k, v in c["by_ref_mb"].items()) + ".",
        "Largest: " + ", ".join(f"`{k}` {mb} MB" for k, mb in c["largest"]) + ".",
        f"Dead: {len(c['dead'])} entries, {c['dead_mb']} MB.",
        gone_line(c["queue_gone"]),
    ]
    if report.get("deleted") is not None:
        out.append(f"Deleted: {report['deleted']} dead entries.")
    return "\n".join(out) + "\n"


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--days", type=int, default=7)
    parser.add_argument("--repo", help="owner/name (default: this checkout's GitHub repository)")
    parser.add_argument("--json", action="store_true", help="print the report as JSON")
    parser.add_argument("--json-out", type=Path, help="also write the JSON report to this file")
    parser.add_argument(
        "--previous", type=Path, help="an earlier --json-out report: each product's test time is compared with its"
    )
    parser.add_argument("--delete-dead-caches", action="store_true")
    parser.add_argument("--caches-only", action="store_true", help="report (and sweep) the caches alone, not the runs")
    args = parser.parse_args()
    repo = args.repo or json.loads(gh("repo", "view", "--json", "nameWithOwner"))["nameWithOwner"]
    if args.caches_only:
        caches, open_prs, queue_refs = collect_caches(repo)
        dead = dead_caches(caches, open_prs)
        for cache, why in dead:
            outcome = "dead"
            if args.delete_dead_caches:
                outcome = "deleted" if delete_cache(repo, cache) else "already gone"
            print(f"{outcome}: {safe(cache['key'])} ({why})")
        print(f"{len(dead)} dead entries, {round(sum(c['size_in_bytes'] for c, _ in dead) / 1024**2)} MB.")
        print(gone_line(summarize_caches(caches, dead, gone_queue_caches(caches, queue_refs, dead))["queue_gone"]))
        return
    products = list(native.catalog.products())
    previous = json.loads(args.previous.read_text(encoding="utf-8")).get("tests") if args.previous else None
    runs, flaky, compiled, tested, caches, open_prs, queue_refs = collect(repo, args.days)
    dead = dead_caches(caches, open_prs)
    report: HealthReport = {
        "repo": repo,
        "days": args.days,
        "generated": datetime.now(timezone.utc).strftime("%Y-%m-%d %H:%M UTC"),
        **summarize_runs(runs, products),
        "flaky": flaky,
        "ccache": ccache_rates(compiled),
        "tests": test_times(tested, previous),
        "allowances": allowance_slack(tested, load_allowances()),
        "apt_steps": step_seconds(runs),
        "caches": summarize_caches(caches, dead, gone_queue_caches(caches, queue_refs, dead)),
    }
    if args.delete_dead_caches:
        report["deleted"] = sum(delete_cache(repo, cache) for cache, _ in dead)
    if args.json_out:
        args.json_out.write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report, indent=2) if args.json else markdown(report), end="")


if __name__ == "__main__":
    main()
