"""Summarize one VST3 run against the duration of the audio it processed."""

from __future__ import annotations

import math
from collections.abc import Sequence

MIB = 1 << 20
PROCESS_COUNTERS = ("process_instructions", "process_cycles")


def _count(value: object, field: str, minimum: int = 0) -> int:
    if type(value) is not int or value < minimum:
        raise ValueError(f"Expected {field} to be an integer >= {minimum}, got {value!r}")
    return value


def summarize(raw: object) -> dict[str, int | float]:
    """Use only active callbacks. The first longest callback supplies all worst_* fields."""
    if not isinstance(raw, dict):
        raise ValueError("Expected a probe result object")
    rate = raw.get("rate")
    if not isinstance(rate, (int, float)) or isinstance(rate, bool) or not math.isfinite(rate) or rate <= 0:
        raise ValueError("Expected a positive finite sample rate")
    budget = _count(raw.get("block"), "block", 1) * 1_000_000_000 / rate
    _count(raw.get("warmup_blocks"), "warmup_blocks")
    process = _count(raw.get("process_cpu_ns"), "process_cpu_ns")
    counters: dict[str, int] = {}
    if any(key in raw for key in PROCESS_COUNTERS):
        counters = {key: _count(raw.get(key), key, 1) for key in PROCESS_COUNTERS}
    blocks_obj = raw.get("blocks")
    if not isinstance(blocks_obj, list) or not blocks_obj:
        raise ValueError("Expected a nonempty list of active blocks")
    blocks: list[tuple[int, int, int, int]] = []
    for i, row in enumerate(blocks_obj):
        if not isinstance(row, list) or len(row) != 4 or any(type(v) is not int or v < 0 for v in row):
            raise ValueError(
                f"Expected blocks[{i}] to contain four nonnegative integers "
                "[wall_ns, thread_cpu_ns, start_lateness_ns, midi_event_count]"
            )
        blocks.append((row[0], row[1], row[2], row[3]))
    memory = raw.get("memory")
    snapshots: dict[str, dict[str, int]] = {}
    for stage in ("before", "prepared", "warm", "end"):
        if not isinstance(memory, dict) or not isinstance(memory.get(stage), dict):
            raise ValueError(f"Expected a memory.{stage} snapshot")
        stage_data = memory[stage]
        snapshots[stage] = {
            field: _count(stage_data.get(field), f"memory.{stage}.{field}")
            for field in ("footprint_bytes", "peak_footprint_bytes", "rss_bytes")
        }

    n = len(blocks)
    wall = [row[0] for row in blocks]
    cpu = [row[1] for row in blocks]
    late = [row[2] for row in blocks]
    midi = [row[3] for row in blocks]
    ordered = sorted(wall)
    worst = wall.index(ordered[-1])
    before, warm, end = snapshots["before"], snapshots["warm"], snapshots["end"]

    def percentile(per_mille: int, samples: Sequence[int] = ordered) -> float:
        # Nearest rank, indexed from zero. Integer arithmetic keeps exact ranks exact.
        return samples[(per_mille * n - 1) // 1000] * 100 / budget

    result: dict[str, int | float] = {
        "n": n,
        "cpu_pct": sum(cpu) * 100 / (budget * n),
        "process_pct": process * 100 / (budget * n),
        "wall_pct": sum(wall) * 100 / (budget * n),
        "p50_pct": percentile(500),
        "p95_pct": percentile(950),
        "p99_pct": percentile(990),
        "p999_pct": percentile(999),
        "p99_cpu_pct": percentile(990, sorted(cpu)),
        "max_pct": ordered[-1] * 100 / budget,
        "max_cpu_pct": max(cpu) * 100 / budget,
        "overruns": sum(w > budget for w in wall),
        "cpu_overruns": sum(c > budget for c in cpu),
        "late_finishes": sum(delay + w > budget for delay, w in zip(late, wall)),
        "worst_block": worst,
        "worst_cpu_pct": cpu[worst] * 100 / budget,
        "worst_late_us": late[worst] / 1000,
        "worst_midi": midi[worst],
        "footprint_mib": (end["footprint_bytes"] - before["footprint_bytes"]) / MIB,
        "peak_mib": (end["peak_footprint_bytes"] - before["footprint_bytes"]) / MIB,
        "growth_mib": (end["footprint_bytes"] - warm["footprint_bytes"]) / MIB,
        "rss_mib": (end["rss_bytes"] - before["rss_bytes"]) / MIB,
    }
    result.update(counters)
    return result
