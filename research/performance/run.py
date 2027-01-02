"""Measure one catalog VST3 at a time in a fresh process. See README.md for the protocol.

After selecting the program the probe waits, for up to 12 s, until the process is idle: a program can start work
on another thread, such as Subprint's print, that would otherwise land during the measurement.
Each trace records that wait as settle_ms. A build whose renders differ across repetitions stops the run, because its
fingerprint and costs then depend on when the work landed.
"""

import argparse
import gzip
import hashlib
import json
import os
import platform
import plistlib
import random
import re
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from factory import catalog
from research.performance.metrics import summarize

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]

ROLES = {
    "bass": ("tract-form", "subprint", "torus-glide", "hba-2x9", "kymogram", "hba-3x12", "varactor"),
    "chord": ("vitrelith", "nitride", "isotidal", "hba-g96", "apside"),
    "kick": ("kick-stencil",),
    "snare": ("strike-body",),
    "audition": ("kindred", "hatflux"),
    "sequence": ("cutline", "stage"),
    "midi-fx": ("prism-vein", "hitglide"),
    "sidechain": ("phase-weld",),
    "mix": (
        "livecut-redux",
        "pole-field",
        "resolvent",
        "backplane",
        "diptych",
        "drive-braid",
        "skewline",
        "wakefield",
        "timeslip",
        "lumenverb",
        "sendust",
        "peak-mantle",
        "orbit-tension",
    ),
}
DEFAULT_ROLE = {slug: role for role, slugs in ROLES.items() for slug in slugs}
CONTROL = "empty-host"
CANDIDATE = "@candidate"
SCHEMA = 2
STATE_TAG = r"[A-Za-z_][A-Za-z0-9_.-]*"


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def command(*args):
    return subprocess.check_output(args, cwd=ROOT, text=True).strip()


def now():
    return datetime.now(timezone.utc).isoformat(timespec="seconds")


def measured():
    """The catalog's instruments and effects: a composer has no factory programs to play."""
    return {slug: item for slug, item in catalog.products().items() if item.get("kind") != "composer"}


def identify(slug, item, directory, program):
    bundle = (directory / (item["name"] + ".vst3")).resolve()
    info = plistlib.loads((bundle / "Contents/Info.plist").read_bytes())
    if info["CFBundleIdentifier"] != item["bundle"]:
        raise ValueError(f"{bundle} does not match the catalog bundle ID")
    # A Kindred kit is a recipe that draws its pads from the open map: the studio set it opens on.
    if slug == "kindred":
        starter = bundle / "Contents/Resources/Kindred Studio/Cutline/Snare 18 · Dry.wav"
        if not starter.is_file():
            raise ValueError(f"{bundle} needs the Kindred Studio samples for its kit")
    presets = ROOT / "products" / slug / "presets"
    lines = (presets / "programs.txt").read_text(encoding="utf-8").splitlines()
    order = [line.strip() for line in lines if line.strip()]
    if not 0 <= program < len(order):
        raise ValueError(f"{slug} has no factory program {program}")
    preset = json.loads((presets / order[program]).read_text(encoding="utf-8"))["name"]
    binary = bundle / "Contents/MacOS" / info["CFBundleExecutable"]
    return bundle, dict(
        name=item["name"],
        version=info["CFBundleShortVersionString"],
        program=program,
        preset=preset,
        sha256=digest(binary),
    )


def plan(slugs, blocks, repeats, seed, paired=False):
    rng = random.Random(seed)
    # Balance order separately for each workload, even if other products are added.
    first = {}
    for repeat in range(1, repeats + 1):
        cases = [(slug, block) for slug in [CONTROL, *slugs] for block in blocks]
        rng.shuffle(cases)
        for slug, block in cases:
            if not paired or slug == CONTROL:
                yield repeat, slug, block
                continue
            if repeat % 2:
                first[slug, block] = rng.randrange(2)
            names = (slug, slug + CANDIDATE)
            if first[slug, block] == repeat % 2:
                names = names[::-1]
            for name in names:
                yield repeat, name, block


def validate(raw, expected, rate, block, seconds):
    for key, value in dict(
        expected, schema=SCHEMA, rate=rate, block=block, warmup_blocks=(2 * rate + block - 1) // block
    ).items():
        if key != "sha256" and raw.get(key) != value:
            raise ValueError(f"Expected {key} {value!r}, got {raw.get(key)!r}")
    if "state_child" in expected:
        child = expected["state_child"]
        if expected.get("slug") == CONTROL or not isinstance(child, str) or not re.fullmatch(STATE_TAG, child):
            raise ValueError(f"Expected a plug-in state_child matching {STATE_TAG}")
        fingerprint = raw.get("state_child_fnv64")
        if not isinstance(fingerprint, str) or not re.fullmatch("[0-9a-f]{16}", fingerprint):
            raise ValueError(f"Expected state_child_fnv64 for {child!r} as 16 lowercase hex digits")
        primes = raw.get("prime_blocks")
        if type(primes) is not int or not (primes == 2 or (primes == 3 and raw.get("program") == 0)):
            raise ValueError("Expected prime_blocks to include one extra stopped block for the state child")
    elif "state_child" in raw or "state_child_fnv64" in raw:
        raise ValueError("Unexpected state_child or state_child_fnv64 in an ungated trace")
    if "name" in expected:
        settle = raw.get("settle_ms")
        if type(settle) is not int or settle < 0:
            raise ValueError("Expected settle_ms, the whole milliseconds the plug-in took to go idle")
    elif "settle_ms" in raw:
        raise ValueError("Unexpected settle_ms for the empty host")
    stats = summarize(raw)
    if stats["n"] != (seconds * rate + block - 1) // block:
        raise ValueError("Incomplete active trace")
    if not 1e-6 < raw["rms"] <= raw["peak"] < float("inf"):
        raise ValueError("Check signal level and routing")
    if raw.get("instrument") is False and not 1e-6 < raw.get("residual_rms", 0) < float("inf"):
        raise ValueError("Check latency-aligned dry signal and effect routing")
    if not re.fullmatch("[0-9a-f]{1,16}", raw.get("output_fnv64", "")):
        raise ValueError("Expected an output fingerprint")
    if "name" in expected and (stats["cpu_pct"] == 0 or stats["process_pct"] == 0):
        raise ValueError("Missing CPU time")
    return stats


def run(args):
    products = measured()
    slugs = args.products or list(products)
    if set(slugs) - products.keys():
        raise ValueError(f"Unknown product, choose from {', '.join(products)}")
    if len(set(slugs)) != len(slugs) or len(set(args.blocks)) != len(args.blocks):
        raise ValueError("Pass each product and block size once")
    paths = {CONTROL: "-"}
    cases = {CONTROL: {"role": "mix"}}
    builds = {"": args.vst3_dir}
    if args.candidate_dir:
        builds[CANDIDATE] = args.candidate_dir
    for slug in slugs:
        for suffix, directory in builds.items():
            key = slug + suffix
            paths[key], case = identify(slug, products[slug], directory, args.program)
            if suffix and case["sha256"] == cases[slug]["sha256"]:
                raise ValueError(f"{slug} has identical executables. Check both builds before comparing.")
            cases[key] = dict(case, role=args.role or DEFAULT_ROLE[slug], vendor=catalog.studio()["publisher"])
            if args.wait_for_state_child is not None:
                cases[key]["state_child"] = args.wait_for_state_child
    order = list(plan(slugs, args.blocks, args.repeats, args.seed, paired=bool(args.candidate_dir)))
    system = {
        key: command("sysctl", "-n", key)
        for key in ("hw.model", "hw.memsize", "hw.physicalcpu", "machdep.cpu.brand_string")
    }
    system.update(
        arch=platform.machine(),
        macos=command("sw_vers", "-productVersion"),
        build=command("sw_vers", "-buildVersion"),
        python=platform.python_version(),
    )
    manifest = dict(
        schema=SCHEMA,
        started=now(),
        system=system,
        checkout=command("git", "rev-parse", "HEAD"),
        sources={name: digest(HERE / name) for name in ("probe.cpp", "run.py", "metrics.py")},
        probe_sha256=digest(args.probe),
        rate=args.rate,
        seconds=args.seconds,
        seed=args.seed,
        blocks=args.blocks,
        repeats=args.repeats,
        cases=cases,
        order=order,
    )
    args.output.mkdir(parents=True)
    (args.output / "manifest.json").write_text(
        json.dumps(manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
    )
    failures = []
    renders = {}
    for index, (repeat, slug, block) in enumerate(order, 1):
        key = f"{repeat}-{slug}-{block}"
        cmd = [
            args.probe,
            paths[slug],
            cases[slug]["role"],
            str(args.rate),
            str(block),
            str(cases[slug].get("program", args.program)),
            str(args.seconds),
        ]
        if "state_child" in cases[slug]:
            cmd.extend(["--wait-for-state-child", cases[slug]["state_child"]])
        start = now()
        load = os.getloadavg()[0]
        try:
            result = subprocess.run(cmd, check=False, capture_output=True, text=True, timeout=42 + 3 * args.seconds)
            if result.returncode:
                raise ValueError(f"exit {result.returncode} {result.stderr.strip()}")
            raw = json.loads(result.stdout)
            stats = validate(raw, cases[slug], args.rate, block, args.seconds)
            raw.update(started=start, load1=load, repeat=repeat, slug=slug)
            renders.setdefault((slug, block), set()).add(raw["output_fnv64"])
            with gzip.open(args.output / (key + ".json.gz"), "wt", encoding="utf-8") as out:
                json.dump(raw, out, separators=(",", ":"))
            print(
                f"{index}/{len(order)} {key} CPU {stats['cpu_pct']:.2f}% "
                f"p99 {stats['p99_pct']:.2f}% max {stats['max_pct']:.2f}% "
                f"over {stats['overruns']} footprint {stats['footprint_mib']:.2f} MiB"
                + (f" idle after {raw['settle_ms'] / 1000:.2f} s" if "settle_ms" in raw else ""),
                flush=True,
            )
        except (ValueError, KeyError, subprocess.TimeoutExpired) as exc:
            failures.append(key)
            print(f"{key} failed: {exc}", file=sys.stderr, flush=True)
    if failures:
        raise SystemExit(f"Incomplete run, check {', '.join(failures)}")
    if digest(args.probe) != manifest["probe_sha256"] or any(
        identify(s, products[s], directory, args.program)[1]["sha256"] != cases[s + suffix]["sha256"]
        for s in slugs
        for suffix, directory in builds.items()
    ):
        raise SystemExit("Probe or plug-in changed during measurement. Discard this run.")
    varied = [f"{slug} at {block} frames" for (slug, block), seen in renders.items() if len(seen) > 1]
    if varied:
        raise SystemExit(
            f"Renders differ across repetitions: {', '.join(varied)}. Find what the plug-in still does "
            "after the probe sees it idle before comparing its costs or audio."
        )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--probe", type=Path, required=True)
    parser.add_argument("--vst3-dir", type=Path, required=True)
    parser.add_argument("--candidate-dir", type=Path, help="Pair each reference with this build in balanced order")
    parser.add_argument("--output", type=Path, required=True, help="New directory for manifest and traces")
    parser.add_argument("--rate", type=int, default=48000)
    parser.add_argument("--blocks", type=int, nargs="+", default=[64, 256])
    parser.add_argument("--program", type=int, default=1, help="Zero-based factory index")
    parser.add_argument(
        "--wait-for-state-child",
        metavar="TAG",
        help="Wait up to 12 s with transport stopped for one session child on each plug-in",
    )
    parser.add_argument("--role", choices=ROLES, help="Override stimulus on one product")
    parser.add_argument("--seconds", type=int, default=4)
    parser.add_argument("--repeats", type=int, default=3)
    parser.add_argument("--seed", type=int, default=2027)
    parser.add_argument("products", nargs="*", help="Catalog slugs, every instrument and effect by default")
    args = parser.parse_args()
    if args.wait_for_state_child is not None and not re.fullmatch(STATE_TAG, args.wait_for_state_child):
        parser.error(f"--wait-for-state-child needs one tag matching {STATE_TAG}")
    if args.role and len(args.products) != 1:
        parser.error("--role needs exactly one product")
    if not (
        8000 <= args.rate <= 192000
        and 1 <= args.seconds <= 120
        and args.repeats >= 1
        and all(16 <= b <= 4096 for b in args.blocks)
    ):
        parser.error("Use 8–192 kHz, 16–4096 frames, 1–120 seconds and at least one repetition")
    run(args)
