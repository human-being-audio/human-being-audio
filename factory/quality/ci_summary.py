"""Write a CI job's ccache hit rate and its tests' times and failures to its GitHub step summary.

    python3 factory/quality/ci_summary.py ccache                                      # after the build
    python3 factory/quality/ci_summary.py junit 'products/<p>/build/*/junit.xml'      # after the tests, pass or fail
    python3 factory/quality/ci_summary.py junit --outcome failure build/ci/junit.xml  # says so if none failed
    python3 factory/quality/ci_summary.py tests                                       # a batch's lines, one notice

Both always exit 0, so a job that broke before it compiled or tested still finishes its summary, saying so. The ccache
numbers are this job's alone: every job sets CCACHE_STATSLOG, and ccache logs each compilation there, so the counters
saved in the restored cache never mix in. The hit rate is also printed as a notice, which ci_health.py reads back, and
a job whose rate cannot be read says why in a warning.

`junit` writes each suite's test count, the sum of its tests' times, its real time and its slowest tests, and prints
them as a `tests` notice, which ci_health.py reads back too. A test that ran out of its time (the test presets'
budget, or its allowance in cmake/test-budget/allowance.json) is an error that says what to do, a test that passed with
more than three quarters of that time gone is a warning that says the same, and a test that passed on a second try,
saying so in a line of its output that begins with RECOVERED, is a warning. GitHub keeps 50 annotations a job, so each
`junit` warns about the NEAR_LISTED tests nearest their time and the summary lists them all, and a job of more products
than that allows sets HBA_TESTS_NOTICES: each `junit` adds its lines to that file, and `tests` prints them as one notice
at the job's end.

`ccache` then evicts every entry this build did not use, when the job set HBA_CCACHE_SINCE (the Unix time it cleared
its ccache) before restoring it: ccache marks an entry used on each hit, so what main saves is one build's entries, not
every entry it ever restored.
"""

from __future__ import annotations

import argparse
import glob
import html
import json
import math
import os
import re
import shutil
import subprocess
import sys
import time
import xml.etree.ElementTree as ET
from collections.abc import Callable, Mapping, Sequence
from pathlib import Path
from typing import Optional, Protocol

NOTICE_TITLE = "ccache"
TESTS_TITLE = "tests"
BUDGET_TITLE = "test budget"
RECOVERED_TITLE = "recovered test"
# How a test that passed on a second try says so: factory/release/standalone-linux.py.
RECOVERED = "Recovered: "
MAX_LISTED = 50
SLOWEST_LISTED = 10
NEAR_LIMIT = 0.75
NEAR_LISTED = 3
OUTPUT_LINES = 30
ROOT = Path(__file__).resolve().parents[2]
PRESETS = ROOT / "cmake/native-presets.json"
ALLOWANCE = ROOT / "cmake/test-budget/allowance.json"
GATHERED = "HBA_TESTS_NOTICES"

CaseResult = tuple[str, float, Optional[str], str]


class _RunResult(Protocol):
    returncode: int
    stdout: str
    stderr: str


class CommandRunner(Protocol):
    def __call__(
        self,
        command: list[str],
        /,
        *,
        capture_output: bool = ...,
        text: bool = ...,
        env: Mapping[str, str] | None = ...,
    ) -> _RunResult: ...


def _run_text(
    command: list[str],
    /,
    *,
    capture_output: bool = True,
    text: bool = True,
    env: Mapping[str, str] | None = None,
) -> subprocess.CompletedProcess[str]:
    if not text:
        raise ValueError("_run_text requires text=True")
    return subprocess.run(command, check=False, capture_output=capture_output, text=True, env=env)


def find_ccache(env: Mapping[str, str] = os.environ) -> str | None:
    # windows-release.ps1 puts the ccache it pins on the PATH of its own process only, and the runner's PATH can hold
    # another: the pinned copy wrote the log, so it reads it.
    tools = env.get("HBA_TOOLS_DIR")
    copies = sorted(glob.glob(os.path.join(tools, "ccache-*", "ccache.exe"))) if tools else []
    return copies[-1] if copies else shutil.which("ccache")


def parse_counters(text: str) -> dict[str, int]:
    """`ccache --print-log-stats` output: one `<counter id>\\t<value>` per line."""
    counters: dict[str, int] = {}
    for line in text.splitlines():
        name, _, value = line.partition("\t")
        if value.strip().isdigit():
            counters[name.strip()] = int(value)
    return counters


def hits_and_lookups(counters: Mapping[str, int]) -> tuple[int, int]:
    hits = counters.get("direct_cache_hit", 0) + counters.get("preprocessed_cache_hit", 0)
    return hits, hits + counters.get("cache_miss", 0)


def hit_line(hits: int, lookups: int) -> str:
    return f"{hits} of {lookups} compilations came from the cache ({100 * hits / lookups:.1f} %)"


def missed_files(log: str | Path) -> list[str]:
    """The sources the stats log records as cache misses, in build order, without the build tree's `../` prefix."""
    missed: list[str] = []
    source: str | None = None
    with open(log, encoding="utf-8", errors="replace") as lines:
        for line in lines:
            line = line.rstrip("\r\n")
            if line.startswith("# "):
                source = line[2:]
            elif line == "cache_miss" and source:
                missed.append(re.sub(r"^(?:\.\.?/)+", "", source.replace("\\", "/")))
                source = None
    return missed


def ccache_report(ccache: str | None, log: str | Path | None, run: CommandRunner = _run_text) -> tuple[str, str]:
    """The summary's markdown and the line to print: a notice with the hit rate, or a warning saying why there is
    none."""

    def problem(reason: str) -> tuple[str, str]:
        return f"### ccache\n\n{html.escape(reason)}\n", f"::warning title={NOTICE_TITLE}::{reason}"

    if not log or not os.path.isfile(log) or os.path.getsize(log) == 0:
        return problem("No compilation went through ccache in this job.")
    if not ccache:
        return problem("ccache is not on this runner, so its log cannot be read.")
    env = {**os.environ, "CCACHE_STATSLOG": str(log)}
    printed = run([ccache, "--print-log-stats"], capture_output=True, text=True, env=env)
    if printed.returncode:
        return problem(f"{ccache} --print-log-stats failed: {printed.stderr.strip()}")
    hits, lookups = hits_and_lookups(parse_counters(printed.stdout))
    if not lookups:
        return problem(f"{ccache} logged no cacheable compilation in {log}.")
    detail = run([ccache, "--show-log-stats", "-v"], capture_output=True, text=True, env=env).stdout.rstrip()
    line = hit_line(hits, lookups)
    markdown = (
        f"### ccache\n\n{line}.\n\n<details><summary>ccache --show-log-stats -v</summary>\n\n"
        f"<pre>{html.escape(detail)}</pre>\n</details>\n"
    )
    missed = missed_files(log)
    if missed:
        listed = missed[:MAX_LISTED] + ([f"and {len(missed) - MAX_LISTED} more"] if len(missed) > MAX_LISTED else [])
        markdown += (
            f"\n<details><summary>The {len(missed)} that missed</summary>\n\n"
            f"<pre>{html.escape(chr(10).join(listed))}</pre>\n</details>\n"
        )
    return markdown, f"::notice title={NOTICE_TITLE}::{line}"


def megabytes(directory: str | Path) -> float:
    total = 0
    for parent, _, files in os.walk(directory):
        for name in files:
            try:
                total += os.path.getsize(os.path.join(parent, name))
            except OSError:
                pass
    return total / 1e6


def keep_this_build(
    ccache: str | None,
    since: str | float | None,
    directory: str | Path | None,
    run: CommandRunner = _run_text,
    now: Callable[[], float] = time.time,
    ref: str | None = None,
) -> tuple[str, str | None]:
    """Evict every entry of the ccache in `directory` that no compilation since the Unix time `since` used or wrote.
    Returns the summary's markdown and a warning to print, or None.

    When `ref` is set and is not `refs/heads/main`, the job never saves `.ccache`, so eviction is skipped after
    verifying `since` (avoiding slow NTFS scans on Windows pull requests and merge-queue runs)."""
    if not ccache or not directory or not os.path.isdir(directory):
        return "", None
    if not since:
        reason = (
            "HBA_CCACHE_SINCE is not set, so the saved cache would keep every entry it restored: write the Unix "
            "time to $GITHUB_ENV where the job clears its ccache, before restoring it"
        )
        return f"\n{html.escape(reason)}.\n", f"::warning title={NOTICE_TITLE}::{reason}"
    if ref and ref != "refs/heads/main":
        return "", None
    before = megabytes(directory)
    # Every entry this build used was touched at or after `since`; the extra second covers its rounding.
    age = math.ceil(now() - float(since)) + 1
    evicted = run([ccache, "--evict-older-than", f"{age}s"], capture_output=True, text=True)
    if evicted.returncode:
        reason = f"{ccache} --evict-older-than {age}s failed: {evicted.stderr.strip()}"
        return f"\n{html.escape(reason)}\n", f"::warning title={NOTICE_TITLE}::{reason}"
    return f"\nKept this build's {megabytes(directory):.0f} MB of the cache's {before:.0f} MB.\n", None


def test_budget(
    presets: Path = PRESETS, allowance: Path = ALLOWANCE
) -> tuple[float | None, dict[tuple[str, str], float]]:
    """The seconds a test may run (the shared test presets' execution.timeout) and each allowed test's own:
    {(product, test): seconds}. Either is None or empty when its file cannot be read."""
    budget: float | None
    try:
        tests = {p["name"]: p for p in json.loads(presets.read_text(encoding="utf-8")).get("testPresets", [])}
        raw_budget = tests.get("tests", {}).get("execution", {}).get("timeout")
        budget = raw_budget if isinstance(raw_budget, (int, float)) and not isinstance(raw_budget, bool) else None
    except (OSError, ValueError):
        budget = None
    try:
        raw_allowed: object = json.loads(allowance.read_text(encoding="utf-8"))
        entries = raw_allowed["allowance"] if isinstance(raw_allowed, dict) else None
        if not isinstance(entries, list):
            raise TypeError("allowance must be a list")
        allowed: dict[tuple[str, str], float] = {}
        for a in entries:
            if not isinstance(a, dict):
                raise TypeError("allowance entry must be a dict")
            seconds = a["seconds"]
            if not isinstance(seconds, (int, float)) or isinstance(seconds, bool):
                raise TypeError("allowance seconds must be numeric")
            allowed[(str(a["product"]), str(a["test"]))] = seconds
    except (OSError, ValueError, KeyError, TypeError):
        allowed = {}
    return budget, allowed


def suite_label(path: str | Path) -> str:
    """What a JUnit file's tests belong to: products/<product>/build/<preset>/junit.xml is <product>; the modules job's
    modules/build<suffix>/ is modules<suffix>."""
    resolved = Path(path).resolve().as_posix()
    product = re.search(r"/products/([^/]+)/build/", resolved)
    if product:
        return str(product.group(1))
    modules = re.search(r"/modules/build([^/]*)/", resolved)
    return f"modules{modules.group(1)}" if modules else Path(path).parent.name


def cell(text: str) -> str:
    return html.escape(text).replace("|", "&#124;")


def command_data(text: str) -> str:
    """Text a workflow command prints as it is."""
    return text.replace("%", "%25").replace("\r", "%0D").replace("\n", "%0A")


def read_cases(suite: ET.Element) -> list[CaseResult]:
    """(name, seconds, failure message or None, last lines of output) for each test case of a JUnit suite."""
    cases: list[CaseResult] = []
    for case in suite.iter("testcase"):
        problem = case.find("failure")
        if problem is None:
            problem = case.find("error")
        message: str | None = None
        if problem is not None or case.get("status") == "fail":
            message = problem.get("message", "") if problem is not None else "Failed"
        output = (case.findtext("system-out") or "").rstrip().splitlines()[-OUTPUT_LINES:]
        try:
            seconds = float(case.get("time", 0))
        except ValueError:
            seconds = 0.0
        cases.append((case.get("name", "?"), seconds, message, "\n".join(output)))
    return cases


def time_limit(label: str, name: str, budget: float | None, allowed: Mapping[tuple[str, str], float]) -> str:
    """Whose limit a test has, in words."""
    allowance = allowed.get((label, name))
    if allowance:
        return f"its allowance of {allowance:g} s in cmake/test-budget/allowance.json"
    return f"the {budget:g} s every test has (cmake/native-presets.json)" if budget else "its time"


def cheaper(has_allowance: bool) -> str:
    """What to do about a test that needs more time than it has, or nearly."""
    return (
        "Make it cheaper (sample its sweep with hba/core/test/sweep.h, render less), split it into tests that each "
        "fit, or "
        + ("raise its allowance" if has_allowance else "add it to cmake/test-budget/allowance.json")
        + " with the reason it needs longer."
    )


def over_budget(
    label: str, name: str, took: float, budget: float | None, allowed: Mapping[tuple[str, str], float]
) -> str:
    """What to do about a test CTest stopped at its time."""
    return (
        f"{label}: “{name}” ran past {time_limit(label, name, budget, allowed)} and was stopped after {took:.0f} s. "
        + cheaper((label, name) in allowed)
    )


def near_budget(
    label: str, name: str, took: float, budget: float | None, allowed: Mapping[tuple[str, str], float]
) -> str:
    """What to do about a test that passed with little of its time left."""
    return (
        f"{label}: “{name}” passed in {took:.1f} s, near {time_limit(label, name, budget, allowed)}: a slower runner "
        "would stop it. " + cheaper((label, name) in allowed)
    )


def junit_report(
    paths: Sequence[str | Path],
    outcome: str | None = None,
    budget_file: Path = PRESETS,
    allowance_file: Path = ALLOWANCE,
) -> tuple[str, list[str]]:
    """The step summary's markdown and the lines to print: for each of CTest's JUnit files, its test count, the sum of
    its tests' times, its real time and its slowest tests (also printed as a `tests` notice), and every failed test,
    with an error saying what to do about one stopped at its time and a warning about one that passed near it. `outcome` is the test step's: with "failure" and no
    failed test, the summary says the step failed elsewhere."""
    if not paths:
        return "### Tests\n\nNo JUnit results: the tests did not run.\n", []
    budget, allowed = test_budget(budget_file, allowance_file)
    markdown: list[str] = []
    lines: list[str] = []
    total = 0
    failed: list[tuple[str, str, str]] = []
    recovered: list[tuple[str, str]] = []
    near: dict[tuple[str, str], tuple[float, float]] = {}
    for path in paths:
        label = suite_label(path)
        try:
            suite = ET.parse(path).getroot()
        except (ET.ParseError, OSError) as error:
            failed.append((str(path), f"unreadable JUnit file: {error}", ""))
            continue
        cases = read_cases(suite)
        total += len(cases)
        for name, took, message, output in cases:
            if message is None:
                tries = [line for line in output.splitlines() if line.startswith(RECOVERED)]
                for said in tries:
                    recovered.append((name, said.removeprefix(RECOVERED)))
                    lines.append(f"::warning title={RECOVERED_TITLE}::{command_data(f'{label}: {name}: {said}')}")
                # A second try's time says nothing about the test's own.
                limit = allowed.get((label, name), budget)
                if limit and took > NEAR_LIMIT * limit and not tries:
                    near[label, name] = max(near.get((label, name), (0.0, 0.0)), (took / limit, took))
                continue
            failed.append((name, message, output))
            if message == "Timeout":
                advice = over_budget(label, name, took, budget, allowed)
                lines.append(f"::error title={BUDGET_TITLE}::{command_data(advice)}")
        if not cases:
            markdown.append(f"### Tests: {html.escape(label)}\n\nThe JUnit file lists no tests.\n")
            continue
        cpu = sum(took for _, took, _, _ in cases)
        real = suite.get("time", "?")
        slowest = sorted(cases, key=lambda case: -case[1])[:SLOWEST_LISTED]
        rows = [
            f"| {took:.1f} | {allowed.get((label, name), budget) or '?'} | {cell(name)} |"
            for name, took, _, _ in slowest
        ]
        markdown.append(
            f"### Tests: {html.escape(label)}\n\n{len(cases)} tests ran for {cpu:.1f} s between them, "
            f"in {real} s.\n\n| Seconds | Budget | Slowest tests |\n|--:|--:|---|\n" + "\n".join(rows) + "\n"
        )
        name, took = slowest[0][0], slowest[0][1]
        notice_lines = [f"{label}: tests={len(cases)} cpu={cpu:.1f} real={real} slowest={took:.1f} {name}"]
        for case_name, case_took, _, _ in sorted(cases, key=lambda case: case[0]):
            if (label, case_name) in allowed and case_name != name:
                notice_lines.append(f"{label}: allowance={case_took:.1f} {case_name}")
        lines.append(f"::notice title={TESTS_TITLE}::{command_data(chr(10).join(notice_lines))}")
    if near:
        nearest = sorted(near.items(), key=lambda item: -item[1][0])
        advice_lines = [near_budget(label, name, took, budget, allowed) for (label, name), (_, took) in nearest]
        warned = advice_lines[:NEAR_LISTED]
        if len(advice_lines) > NEAR_LISTED:
            warned[-1] += f" {len(advice_lines) - NEAR_LISTED} more near their time are in the job's summary."
        lines += [f"::warning title={BUDGET_TITLE}::{command_data(advice)}" for advice in warned]
        markdown.append(
            "### Tests near their time\n\n" + "\n".join(f"- {html.escape(advice)}" for advice in advice_lines) + "\n"
        )
    if failed:
        out = [f"### Failed tests\n\n{len(failed)} of {total} tests failed.\n"]
        for name, message, output in failed[:MAX_LISTED]:
            out.append(f"- **{html.escape(name)}**: {html.escape(message)}")
            if output:
                out.append(
                    f"  <details><summary>Last lines of its output</summary><pre>{html.escape(output)}</pre></details>"
                )
        if len(failed) > MAX_LISTED:
            out.append(f"- and {len(failed) - MAX_LISTED} more: see the uploaded JUnit file.")
        markdown.append("\n".join(out) + "\n")
    elif outcome == "failure":
        markdown.append(f"### Failed tests\n\nNone of {total} tests failed: the step failed elsewhere.\n")
    if recovered:
        markdown.append(
            "### Recovered tests\n\nThese passed on a second try:\n\n"
            + "\n".join(f"- **{html.escape(name)}**: {html.escape(said)}" for name, said in recovered)
            + "\n"
        )
    return "\n".join(markdown), lines


def gather(lines: list[str], path: str | Path | None) -> list[str]:
    """`lines` to print, less the `tests` notices, which are added to `path`'s when it is set."""
    if not path:
        return lines
    prefix = f"::notice title={TESTS_TITLE}::"
    with open(path, "a", encoding="utf-8") as gathered:
        gathered.writelines(line.removeprefix(prefix) + "\n" for line in lines if line.startswith(prefix))
    return [line for line in lines if not line.startswith(prefix)]


def gathered_notice(path: str | Path | None) -> str | None:
    """The `tests` lines gathered in `path` as one notice, a line each, or None."""
    try:
        bodies = [line for line in Path(path).read_text(encoding="utf-8").splitlines() if line] if path else []
    except FileNotFoundError:
        bodies = []
    return f"::notice title={TESTS_TITLE}::" + "%0A".join(bodies) if bodies else None


def write_summary(markdown: str, env: Mapping[str, str] = os.environ) -> None:
    path = env.get("GITHUB_STEP_SUMMARY")
    if path:
        with open(path, "a", encoding="utf-8") as summary:
            summary.write(markdown + "\n")
    else:
        print(markdown)


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    actions = parser.add_subparsers(dest="action", required=True)
    actions.add_parser("ccache")
    junit = actions.add_parser("junit")
    junit.add_argument(
        "--outcome",
        help="the test step's outcome: with failure, a summary with no failed test says the step failed elsewhere",
    )
    junit.add_argument("patterns", nargs="+", help="JUnit files or glob patterns")
    actions.add_parser("tests", help=f"print the `tests` lines gathered in {GATHERED} as one notice")
    args = parser.parse_args(argv)
    try:
        markdown: str | None
        if args.action == "ccache":
            ccache = find_ccache()
            markdown, notice = ccache_report(ccache, os.environ.get("CCACHE_STATSLOG"))
            kept, warning = keep_this_build(
                ccache,
                os.environ.get("HBA_CCACHE_SINCE"),
                os.environ.get("CCACHE_DIR"),
                ref=os.environ.get("GITHUB_REF"),
            )
            markdown += kept
            for line in (notice, warning or kept.strip()):
                if line:
                    print(line)
        elif args.action == "tests":
            markdown = None
            notice = gathered_notice(os.environ.get(GATHERED))
            if notice:
                print(notice)
        else:
            markdown, lines = junit_report(
                sorted({p for pattern in args.patterns for p in glob.glob(pattern)}), args.outcome
            )
            for line in gather(lines, os.environ.get(GATHERED)):
                print(line)
        if markdown is not None:
            write_summary(markdown)
    except Exception as error:  # The summary is a courtesy: it must never be the reason a job fails.
        print(f"::warning::ci_summary.py {args.action}: {error}", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
