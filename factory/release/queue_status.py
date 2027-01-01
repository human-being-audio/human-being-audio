"""Read the merge queue into main in one screen, ending with what it needs from someone.

    python3 factory/release/queue_status.py [--issue] [--build-main] [--start-daily] [--comment-conflicts] [--json]
                                            [--dry-run]

Prints the minutes since the last merge to main; whether main's newest finished build (a run of
native.yml on the branch main, started by Queue watch, its timer or by hand) passed, and whether
main's head is built yet; each queue entry with its merge-group run's jobs still waiting or running
per platform and the names of any that failed; open pull requests the queue ejected; who holds the
runners now; and GitHub's own word on Actions when it isn't "operational". A job GitHub cancelled
before any runner took it says nothing about the change: such a build doesn't turn main red, and a
queue entry it put out is told to queue again. The last line is the verdict
and the next action, the first that holds of: main is red (that build failed), failing (a queue
entry's run failed, or a pull request was ejected), stalled (pull requests queued and no merge for
STALL_MINUTES), unreadable (gh couldn't read what the verdict needs: never "moving"), waiting on
runners, moving. The queue stalls an hour after the later of the last merge and when its longest-waiting entry was
queued: an entry queued after a quiet spell has had no time to merge.

Open pull requests into main are paired before either reaches the queue. git fetches their heads into
refs/queue-watch/, merges each onto main with git merge-tree, and merges two that change a common path with each
other on top of main. Of two that conflict, one in the merge queue lands first, then one with auto-merge on, then
the older; the later takes the conflict in. The screen lists the pairs and the pull requests that conflict with
main itself, and the verdict line names the pairs. git runs in the current directory, whose remote origin must be
the repository; without one the pairs are unread, which leaves the verdict as it is. --comment-conflicts keeps one
comment on each later pull request, naming the earlier one, the files and what to do, and deletes it once they no
longer conflict. --json prints the verdict, the pairs and the screen as JSON instead.

Exits 0 when the queue is moving or waiting on runners, 1 when main is red or the queue is stalled
or failing, 2 when it couldn't be read. --issue keeps one open "Merge queue: <verdict>" issue while
main is red or the queue is stalled or failing (queue-watch.yml): opens it, comments when the
verdict changes, closes it when main is green and the queue moves again, and then exits 0, so the
alarm is the issue rather than a failed run every quarter hour. --build-main starts main's build
(gh workflow run native.yml --ref main) when main's head has no finished build, none is building or
waiting, and the newest started BUILD_EVERY_MINUTES ago or more (MAIN_YIELDS_MINUTES while pull requests
wait in the queue): GitHub's own timers ran 7 to 12 hours late on this repository, or never (measured
2026-12-06 and 12-07). --start-daily starts each of DAILY's workflows when its newest daily check on main started a day ago
or more, the bundle only once the queue is empty or MAIN_YIELDS_MINUTES later still: their timers ran 7 to 17
hours late (measured 2026-12-06 to 12-13). --dry-run prints the issue, build and comment commands instead of
running them. Times are printed on the owner's clock, America/New_York.

Every read goes through gh (GH_REPO, else studio.json's repository). Python 3.9, standard library.
"""

from __future__ import annotations

import argparse
import collections
import contextlib
import datetime
import json
import os
import re
import shlex
import subprocess
import sys
import time
import urllib.request
import zoneinfo
from collections.abc import Callable, Collection, Mapping, Sequence
from pathlib import Path
from typing import NamedTuple, Protocol, TypedDict, TypeVar

_T = TypeVar("_T")


class Verdict(NamedTuple):
    kind: str
    reason: str
    action: str


class JobInfo(TypedDict, total=False):
    name: str
    status: str
    conclusion: str | None
    labels: Sequence[str]
    runner: str | None


class _RunInfoOptional(TypedDict, total=False):
    sha: str
    title: str
    conclusion: str | None
    branch: str | None


class RunInfo(_RunInfoOptional):
    id: int
    event: str
    status: str
    created: str


class QueueEntry(TypedDict):
    position: int
    state: str
    enqueued: str
    number: int
    title: str


class _PrInfoOptional(TypedDict, total=False):
    branch: str
    base: str


class PrInfo(_PrInfoOptional):
    number: int
    title: str
    draft: bool
    auto_merge: bool


class Conflict(NamedTuple):
    first: PrInfo
    later: PrInfo
    why: str
    files: tuple[str, ...]


class ConflictReport(TypedDict):
    pairs: list[Conflict] | None
    with_main: list[int] | None
    checked: list[int]
    unread: str | None


class IssueInfo(TypedDict):
    number: int
    title: str
    body: str


class CommentInfo(TypedDict):
    id: int
    body: str


class _SnapshotOptional(TypedDict, total=False):
    main_sha: str | None
    actions: str | None
    daily: dict[str, list[RunInfo] | None] | None
    conflicts: ConflictReport | None


class Snapshot(_SnapshotOptional):
    now: datetime.datetime
    last_merge: datetime.datetime | None
    queue: list[QueueEntry] | None
    queue_runs: list[RunInfo] | None
    active_runs: list[RunInfo] | None
    open_prs: list[PrInfo] | None
    main_runs: list[RunInfo] | None
    jobs: dict[int, list[JobInfo]]
    unread: list[str]


class GhRunner(Protocol):
    def __call__(self, *args: str) -> str: ...


class GitRunner(Protocol):
    def __call__(self, *args: str, ok: Collection[int] = ...) -> tuple[int, str]: ...


ROOT = Path(__file__).resolve().parents[2]
STALL_MINUTES = 60
BUILD_EVERY_MINUTES = 120
# Main's build plans every product on macOS and the account gets about two macOS runners: started while the
# queue waits, it holds them until GitHub cancels the queue's own macOS jobs, which puts those pull requests
# out. So it waits for an empty queue, up to this long.
MAIN_YIELDS_MINUTES = 360
STATUS_URL = "https://www.githubstatus.com/api/v2/components.json"
# A queue entry's run is created after the entry; an older run on its branch is an earlier attempt.
RUN_SLACK = datetime.timedelta(minutes=1)
QUEUE_BRANCH = re.compile(r"gh-readonly-queue/main/pr-(\d+)-")
FAILED = {"failure", "timed_out", "startup_failure"}
RUNNING = {"in_progress"}
WAITING = {"queued", "waiting", "pending", "requested"}
GATE = "Studio PR checks"
PLATFORMS = (("macos", "macOS"), ("windows", "Windows"), ("ubuntu", "Linux"))
ISSUE_PREFIX = "Merge queue: "
ALARMS = {"main is red", "stalled", "failing"}
# A pull request's own run can be built against an older main, so it doesn't prove the branch against the
# shared-kit APIs and repo rules that pull requests ahead of it in the queue changed.
PROVE = (
    "run `python3 -m unittest discover -s factory/quality` and build the product (the pull request's own run "
    "doesn't prove the branch against current main)"
)
EXIT = {"moving": 0, "waiting on runners": 0, "main is red": 1, "stalled": 1, "failing": 1, "unreadable": 2}
# The workflow whose runs on the branch main build every product. Pull requests and the merge queue run it on
# other refs.
MAIN_WORKFLOW = "native.yml"
# What starts one of main's builds. A fork's pull request from its own branch "main" is listed with them.
MAIN_EVENTS = {"push", "schedule", "workflow_dispatch"}
# Each daily workflow and the inputs that make a dispatched run do what its timer's would. The bundle builds every
# paid product on macOS when a release is newer than the bundle on sale, so like main's build it yields to the queue.
DAILY = {"bundle.yml": ("-f", "nightly=true"), "store-watch.yml": ()}
DAILY_YIELDS = {"bundle.yml"}
DAILY_MINUTES = 24 * 60
# The owner reads the screen and the alarm issues in Boston.
OWNER_CLOCK = zoneinfo.ZoneInfo("America/New_York")
# A build started by gh workflow run is listed some seconds later; the next Queue watch run must find it.
BUILD_LISTED_TRIES, BUILD_LISTED_SECONDS = 6, 5
# Completed runs that say nothing about main: a cancelled run neither breaks nor clears it.
NO_ANSWER = {"cancelled", "skipped", "neutral", "stale", ""}


def parse_time(text: str) -> datetime.datetime:
    return datetime.datetime.fromisoformat(text.replace("Z", "+00:00"))


def platform(labels: Sequence[str]) -> str:
    for prefix, name in PLATFORMS:
        if any(label.startswith(prefix) for label in labels):
            return name
    return labels[0] if labels else "unlabelled"


def pr_of(branch: str | None) -> int | None:
    match = QUEUE_BRANCH.match(branch or "")
    return int(match[1]) if match else None


def latest_run(number: int, runs: Sequence[RunInfo], since: datetime.datetime | None = None) -> RunInfo | None:
    """The newest merge-group run for pull request `number`, created no earlier than `since` less RUN_SLACK."""
    mine = [
        run
        for run in runs
        if pr_of(run.get("branch")) == number and (since is None or parse_time(run["created"]) >= since - RUN_SLACK)
    ]
    return max(mine, key=lambda run: run["created"], default=None)


def failed_jobs(jobs: Sequence[JobInfo]) -> list[str]:
    """Failed jobs' names in the order the run lists them, the gate last: it fails because another did."""
    names = [job.get("name", "") for job in jobs if job.get("conclusion") in FAILED]
    return sorted(names, key=lambda name: name == GATE)


def unstarted(jobs: Sequence[JobInfo] | None) -> list[str]:
    """The jobs GitHub cancelled before any runner took them: it gives up on one that waits too long."""
    return [job.get("name", "") for job in jobs or [] if job.get("conclusion") == "cancelled" and not job.get("runner")]


def no_runner(jobs: Sequence[JobInfo] | None) -> bool:
    """True when nothing failed but the gate, and it failed for jobs no runner took: no answer about the change.
    A job cancelled after a runner took it (a timeout, or someone's cancel) is an answer still owed."""
    cancelled = [job for job in jobs or [] if job.get("conclusion") == "cancelled"]
    return failed_jobs(jobs or []) == [GATE] and len(unstarted(jobs)) == len(cancelled) > 0


def run_failed(run: RunInfo, jobs: Sequence[JobInfo] | None) -> list[str]:
    """The failed jobs' names, or [] if nothing failed. A run that failed without a failed job reads as ["the run"]."""
    if no_runner(jobs):
        return [f"{unstarted(jobs)[0]} (GitHub cancelled it before any runner took it: queue the pull request again)"]
    names = failed_jobs(jobs or [])
    if not names and run["status"] == "completed" and run.get("conclusion") in FAILED:
        return ["the run"]
    return names


def tally(jobs: Sequence[JobInfo]) -> dict[str, list[int]]:
    """{platform: [running, waiting]} over jobs that haven't finished."""
    counts: dict[str, list[int]] = collections.defaultdict(lambda: [0, 0])
    for job in jobs:
        status = job.get("status", "")
        labels = job.get("labels", ())
        if status in RUNNING:
            counts[platform(labels)][0] += 1
        elif status in WAITING:
            counts[platform(labels)][1] += 1
    return dict(counts)


def describe(counts: Mapping[str, Sequence[int]]) -> str:
    return (
        ", ".join(f"{name} {running} running, {waiting} waiting" for name, (running, waiting) in sorted(counts.items()))
        or "no jobs waiting or running"
    )


def minutes_since(then: datetime.datetime, now: datetime.datetime) -> int:
    return int((now - then).total_seconds() // 60)


def clock(moment: datetime.datetime, form: str = "%Y-%m-%d %H:%M %Z") -> str:
    return moment.astimezone(OWNER_CLOCK).strftime(form)


def stalled_since(snapshot: Snapshot) -> datetime.datetime | None:
    """When the queue last moved: the later of the last merge and when its longest-waiting entry was queued. None with
    an empty or unread queue or an unread last merge."""
    queue, last = snapshot["queue"], snapshot["last_merge"]
    if not queue or last is None:
        return None
    return max(last, min(parse_time(entry["enqueued"]) for entry in queue))


def entries(snapshot: Snapshot) -> list[tuple[QueueEntry, RunInfo | None, list[JobInfo] | None, list[str]]]:
    """Each queue entry with its run (or None), that run's jobs (None if unread) and failed job names."""
    rows: list[tuple[QueueEntry, RunInfo | None, list[JobInfo] | None, list[str]]] = []
    for entry in snapshot["queue"] or []:
        run = latest_run(entry["number"], snapshot["queue_runs"] or [], parse_time(entry["enqueued"]))
        jobs = snapshot["jobs"].get(run["id"]) if run else None
        failed = run_failed(run, jobs) if run else []
        rows.append((entry, run, jobs, failed))
    return rows


def ejected(snapshot: Snapshot) -> list[tuple[PrInfo, str]] | None:
    """Open pull requests out of the queue with auto-merge off whose newest merge-group run failed:
    (pull request, first failed job's name). Drafts are parked on purpose."""
    if snapshot["queue"] is None or snapshot["queue_runs"] is None or snapshot["open_prs"] is None:
        return None
    queued = {entry["number"] for entry in snapshot["queue"]}
    found: list[tuple[PrInfo, str]] = []
    for pr in snapshot["open_prs"]:
        if pr["number"] in queued or pr["auto_merge"] or pr["draft"]:
            continue
        run = latest_run(pr["number"], snapshot["queue_runs"])
        if run is None or run["status"] != "completed":
            continue
        failed = run_failed(run, snapshot["jobs"].get(run["id"]))
        if failed or run.get("conclusion") in FAILED:
            found.append((pr, (failed or ["the run"])[0]))
    return found


def holders(snapshot: Snapshot) -> tuple[dict[str, dict[str, list[int]]], dict[str, list[str]]]:
    """{platform: {"merge queue"|"pull request"|event: [running, waiting]}} over every active run, and
    {platform: pull-request branches with a job running there}."""
    held: dict[str, dict[str, list[int]]] = collections.defaultdict(lambda: collections.defaultdict(lambda: [0, 0]))
    branches: dict[str, list[str]] = collections.defaultdict(list)
    for run in snapshot["active_runs"] or []:
        jobs = snapshot["jobs"].get(run["id"]) or []
        kind = {"merge_group": "merge queue", "pull_request": "pull request"}.get(run["event"], run["event"])
        branch = run.get("branch")
        for name, (running, waiting) in tally(jobs).items():
            held[name][kind][0] += running
            held[name][kind][1] += waiting
            if kind == "pull request" and running and branch and branch not in branches[name]:
                branches[name].append(branch)
    return {name: dict(kinds) for name, kinds in held.items()}, dict(branches)


def answered(main_runs: Sequence[RunInfo] | None, jobs: Mapping[int, Sequence[JobInfo]]) -> list[RunInfo]:
    """main's finished builds that say whether main works: not the cancelled, nor one whose jobs found no runner."""
    return [
        run
        for run in main_runs or []
        if run["status"] == "completed"
        and run.get("conclusion") not in NO_ANSWER
        and not no_runner(jobs.get(run["id"]))
    ]


def red_run(main_runs: Sequence[RunInfo] | None, jobs: Mapping[int, Sequence[JobInfo]]) -> RunInfo | None:
    """main's newest build that gave an answer, if it failed; else None. One still running clears nothing."""
    newest = max(answered(main_runs, jobs), key=lambda run: run["created"], default=None)
    return newest if newest and newest.get("conclusion") in FAILED else None


def main_build_due(snapshot: Snapshot) -> bool:
    """Whether to start main's build now: no finished build answers for main's head, none is building or waiting,
    and the newest started BUILD_EVERY_MINUTES ago or more, or MAIN_YIELDS_MINUTES while the queue holds pull
    requests or couldn't be read. Unread, with no build to date from, or while GitHub reports Actions down (a build
    started then may appear late, after the next has been started too), it isn't."""
    runs, head = snapshot["main_runs"], snapshot.get("main_sha")
    if not runs or not head or outage(snapshot) or any(run["status"] != "completed" for run in runs):
        return False
    if any(run.get("sha") == head for run in answered(runs, snapshot["jobs"])):
        return False
    newest = max(runs, key=lambda run: run["created"])
    every = BUILD_EVERY_MINUTES if snapshot["queue"] == [] else MAIN_YIELDS_MINUTES
    return minutes_since(parse_time(newest["created"]), snapshot["now"]) >= every


def latest_daily(workflow: str, runs: Sequence[RunInfo]) -> RunInfo | None:
    return max(
        (
            run
            for run in runs
            if workflow != "bundle.yml" or run["event"] == "schedule" or run.get("title") == "Keep All Plugins current"
        ),
        key=lambda run: run["created"],
        default=None,
    )


def daily_due(snapshot: Snapshot) -> list[str]:
    """The DAILY workflows to start now: each whose runs on main were read, none running or waiting, the newest started
    DAILY_MINUTES ago or more, and one in DAILY_YIELDS only once the queue is empty or MAIN_YIELDS_MINUTES later still.
    Never one with no run on main to count from, nor while GitHub reports Actions down."""
    if outage(snapshot):
        return []
    due: list[str] = []
    for workflow, runs in (snapshot.get("daily") or {}).items():
        if not runs or any(run["status"] != "completed" for run in runs):
            continue
        newest = latest_daily(workflow, runs)
        if newest is None:
            continue
        after = DAILY_MINUTES + (MAIN_YIELDS_MINUTES if workflow in DAILY_YIELDS and snapshot["queue"] != [] else 0)
        if minutes_since(parse_time(newest["created"]), snapshot["now"]) >= after:
            due.append(workflow)
    return due


def outage(snapshot: Snapshot) -> str | None:
    """GitHub's word on Actions when it isn't working ("major outage"), else None."""
    status = snapshot.get("actions")
    return None if status in (None, "operational") else status.replace("_", " ")


def assess(snapshot: Snapshot) -> Verdict:
    """The verdict over plain data, with no network: `snapshot` is what read() returns."""
    now, queue = snapshot["now"], snapshot["queue"]
    failures: list[str] = []
    if queue is not None and snapshot["queue_runs"] is not None:
        for entry, _run, _, failed in entries(snapshot):
            if failed:
                failures.append(f"#{entry['number']} in the queue: its merge-group run failed at {failed[0]}")
            elif entry["state"] == "UNMERGEABLE":
                failures.append(f"#{entry['number']} in the queue is unmergeable")
    for pr, job in ejected(snapshot) or []:
        failures.append(
            f"#{pr['number']} was ejected from the queue (auto-merge is off): its merge-group run failed at {job}"
        )
    last = snapshot["last_merge"]
    held, branches = holders(snapshot)
    starved = starving(snapshot, held, branches)
    stall: str | None = None
    since = stalled_since(snapshot)
    if since is not None and queue and last is not None and minutes_since(since, now) >= STALL_MINUTES:
        first = min(parse_time(entry["enqueued"]) for entry in queue)
        stall = (
            f"{len(queue)} pull request{'s' * (len(queue) != 1)} queued, the first since {clock(first)}, and "
            f"nothing merged to main since {clock(last)}"
        )
    broken = red_run(snapshot["main_runs"], snapshot["jobs"])
    if broken:
        failed = run_failed(broken, snapshot["jobs"].get(broken["id"]))
        title = broken.get("title") or ""
        first_line = title.splitlines()[0] if title else "its commit"
        sha = broken.get("sha", "")
        return Verdict(
            "main is red",
            f"main's build of {sha[:8]} ({first_line}) failed at {', '.join(failed) or 'the run'}",
            f"before anything else merges, its author fixes forward or reverts {sha[:8]}, and "
            "tells the owner: a merge on top of a red main hides which commit broke it",
        )
    if failures:
        return Verdict(
            "failing",
            "; ".join(failures + ([stall] if stall else [])),
            "a pull request is its author's until it is on main: read the failed job, merge origin/main, "
            f"{PROVE}, fix, push and enable auto-merge again (an ejected pull request has auto-merge off "
            "and nothing else says so)"
            + ("; with pull requests waiting, an hour without a merge is an alarm: tell the owner" if stall else ""),
        )
    if stall:
        down = outage(snapshot)
        action = (
            f"GitHub reports Actions {down} (githubstatus.com), so there is nothing here to fix: tell the "
            "owner, and when it clears close and reopen any pull request that got no run"
            if down
            else f"pull-request runs on {starved} hold runners the queue needs: tell the owner, whose call it "
            "is to cancel them; don't re-run or push pull requests that build every product meanwhile"
            if starved
            else "with pull requests waiting, an hour without a merge is an alarm: read the first entry's run "
            "and tell the owner"
        )
        return Verdict("stalled", stall, action)
    if snapshot["unread"]:
        return Verdict(
            "unreadable",
            "couldn't read " + "; ".join(snapshot["unread"]),
            "check gh auth status and run this again; until it reads, the queue's state is unknown",
        )
    if starved:
        return Verdict(
            "waiting on runners",
            f"pull-request runs on {starved} hold macOS or other runners the queue's jobs wait for",
            "don't re-run or push pull requests that build every product until "
            "the queue drains; cancelling or re-running another agent's run is the owner's call",
        )
    if not queue:
        return Verdict("moving", "the queue is empty", f"before enabling auto-merge, merge origin/main, {PROVE}")
    reason = (
        f"{len(queue)} queued, last merge {minutes_since(last, now)} minutes ago"
        if last is not None
        else f"{len(queue)} queued"
    )
    return Verdict(
        "moving",
        reason,
        "a pull request is its author's until it is on main: run this again when notified, and before "
        f"enabling auto-merge on another, merge origin/main, {PROVE}",
    )


def starving(
    snapshot: Snapshot,
    held: Mapping[str, Mapping[str, Sequence[int]]],
    branches: Mapping[str, Sequence[str]],
) -> str:
    """The pull-request branches running jobs on a platform where a queue entry's jobs wait, or ""."""
    names: list[str] = []
    for _, _run, jobs, _ in entries(snapshot):
        for name, (_, waiting) in tally(jobs or []).items():
            if waiting and held.get(name, {}).get("pull request", [0, 0])[0]:
                names += [branch for branch in branches.get(name, []) if branch not in names]
    return ", ".join(names)


def screen(snapshot: Snapshot, verdict: Verdict) -> list[str]:
    now, last = snapshot["now"], snapshot["last_merge"]
    lines = [
        f"Last merge to main: {minutes_since(last, now)} minutes ago ({clock(last, '%H:%M %Z')})"
        if last
        else "Last merge to main: unread"
    ]
    down = outage(snapshot)
    if down:
        lines.append(
            f"GitHub Actions: {down} (githubstatus.com). Runs may not start, and a pull request opened "
            "meanwhile may get none: when it clears, close and reopen it"
        )
    main_runs = snapshot["main_runs"]
    if main_runs is None:
        lines.append("Main's builds: unread")
    else:
        broken = red_run(main_runs, snapshot["jobs"])
        finished = answered(main_runs, snapshot["jobs"])
        newest = broken or max(finished, key=lambda run: run["created"], default=None)
        if broken is not None:
            lines.append(f"Main: red since {broken.get('sha', '')[:8]}")
        elif newest is not None:
            lines.append(f"Main: green (newest finished build, {newest.get('sha', '')[:8]}, passed)")
        else:
            lines.append("Main: no finished build to judge")
        head = snapshot.get("main_sha")
        if head and main_runs and not any(run.get("sha") == head for run in finished):
            started = max(main_runs, key=lambda run: run["created"])
            lines.append(
                f"  main's head {head[:8]} has no finished build; the newest started "
                f"{minutes_since(parse_time(started['created']), now)} minutes ago"
            )
    daily = snapshot.get("daily")
    if daily:
        lines.append("Daily runs: " + "; ".join(daily_line(workflow, runs, now) for workflow, runs in daily.items()))
    queue = snapshot["queue"]
    if queue is None:
        lines.append("Queue: unread")
    else:
        lines.append(f"Queue: {len(queue)} entr{'y' if len(queue) == 1 else 'ies'}")
        for entry, run, jobs, failed in entries(snapshot):
            lines.append(f"  {entry['position']}. #{entry['number']} {entry['title'][:70]} [{entry['state']}]")
            if run is None:
                lines.append("     no merge-group run yet")
            elif jobs is None:
                lines.append(f"     run {run['id']} {run['status']}: jobs unread")
            else:
                lines.append(f"     run {run['id']} {run['status']}: {describe(tally(jobs))}")
            if failed:
                lines.append(f"     failed: {', '.join(failed)}")
    gone = ejected(snapshot)
    if gone is None:
        lines.append("Ejected: unread")
    elif not gone:
        lines.append("Ejected: none")
    else:
        lines.append("Ejected (open, auto-merge off, newest merge-group run failed):")
        lines += [f"  #{pr['number']} {pr['title'][:70]}: failed at {job}" for pr, job in gone]
    held, branches = holders(snapshot)
    if snapshot["active_runs"] is None:
        lines.append("Runners: unread")
    else:
        lines.append("Runners (running/waiting jobs):" if held else "Runners: no jobs running or waiting")
        for name in sorted(held):
            parts = ", ".join(f"{kind} {running}/{waiting}" for kind, (running, waiting) in sorted(held[name].items()))
            lines.append(f"  {name}: {parts}")
            if branches.get(name):
                lines.append(f"    pull-request runs holding {name}: {', '.join(branches[name])}")
    lines += conflict_lines(snapshot.get("conflicts"))
    for what in snapshot["unread"]:
        lines.append(f"Couldn't read {what}")
    lines.append(verdict_line(verdict, snapshot.get("conflicts")))
    return lines


def daily_line(workflow: str, runs: Sequence[RunInfo] | None, now: datetime.datetime) -> str:
    if runs is None:
        return f"{workflow} unread"
    if not runs:
        return f"{workflow} never ran on main"
    newest = latest_daily(workflow, runs)
    if newest is None:
        return f"{workflow} no recent nightly check"
    return (
        f"{workflow} started {minutes_since(parse_time(newest['created']), now) // 60} hours ago "
        f"({newest.get('conclusion') or newest['status']})"
    )


def verdict_line(verdict: Verdict, found: ConflictReport | None = None) -> str:
    """The verdict and the next action; with `found`, what find_conflicts() returned, the conflicting pairs too.
    They change no verdict: the merge queue's alarm issue is kept from the verdict alone."""
    line = f"Verdict: {verdict.kind}: {verdict.reason}. Next: {verdict.action}."
    found_pairs = found["pairs"] if found else None
    if found_pairs:
        pairs = "; ".join(
            f"#{pair.later['number']} takes in #{pair.first['number']} ({len(pair.files)} "
            f"file{'s' * (len(pair.files) != 1)})"
            for pair in found_pairs
        )
        line += (
            f" Conflicts: {pairs}. Before it queues, each later pull request merges the earlier one's branch "
            "with rerere in a scratch worktree, or waits for it to land, as its comment says."
        )
    return line


class GhError(RuntimeError):
    pass


def gh(*args: str) -> str:
    try:
        done = subprocess.run(["gh", *args], check=False, capture_output=True, text=True, timeout=60)
    except (OSError, subprocess.TimeoutExpired) as error:
        raise GhError(f"gh {args[0]}: {error}") from error
    if done.returncode:
        raise GhError(f"gh {' '.join(args[:2])}: {done.stderr.strip() or 'exit ' + str(done.returncode)}")
    return done.stdout


def repository() -> str:
    if os.environ.get("GH_REPO"):
        return os.environ["GH_REPO"]
    url = str(json.loads((ROOT / "studio.json").read_text())["repository"])
    return "/".join(url.rstrip("/").split("/")[-2:])


QUEUE_QUERY = """query($owner: String!, $name: String!) {
  repository(owner: $owner, name: $name) {
    mergeQueue(branch: "main") {
      entries(first: 100) { nodes { position state enqueuedAt pullRequest { number title } } }
    }
  }
}"""
RUN_FIELDS = "databaseId,event,status,conclusion,headBranch,createdAt,headSha,displayTitle"


def runs_of(rows: Sequence[Mapping[str, object]]) -> list[RunInfo]:
    out: list[RunInfo] = []
    for row in rows:
        run_id = row["databaseId"]
        if not isinstance(run_id, int):
            raise TypeError(f"expected int databaseId, got {run_id!r}")
        conclusion = row["conclusion"]
        branch = row["headBranch"]
        out.append(
            {
                "id": run_id,
                "event": str(row["event"]),
                "status": str(row["status"]),
                "conclusion": str(conclusion) if conclusion is not None else None,
                "branch": str(branch) if branch is not None else None,
                "created": str(row["createdAt"]),
                "sha": str(row.get("headSha", "")),
                "title": str(row.get("displayTitle", "")),
            }
        )
    return out


def read(repo: str, now: datetime.datetime, run: GhRunner = gh) -> Snapshot:
    """Everything assess() needs, read with gh. What can't be read is None and named in "unread"."""
    owner, name = repo.split("/")
    snapshot: Snapshot = {
        "now": now,
        "last_merge": None,
        "queue": None,
        "queue_runs": None,
        "active_runs": None,
        "open_prs": None,
        "main_runs": None,
        "main_sha": None,
        "actions": None,
        "jobs": {},
        "unread": [],
    }

    def attempt(what: str, read_it: Callable[[], _T]) -> _T | None:
        try:
            return read_it()
        except (GhError, ValueError, KeyError, TypeError) as error:
            snapshot["unread"].append(f"{what} ({error})")
            return None

    def last_merge() -> datetime.datetime:
        # The queue dates an entry's commit when it is queued, an hour early under load (measured 2026-12-07:
        # 53 minutes), so the pull request's own merge time is read first.
        merged = [
            str(pull["merged_at"])
            for pull in json.loads(run("api", f"repos/{repo}/commits/main/pulls"))
            if pull.get("merged_at")
        ]
        if merged:
            return parse_time(max(merged))
        return parse_time(str(json.loads(run("api", f"repos/{repo}/commits/main"))["commit"]["committer"]["date"]))

    snapshot["last_merge"] = attempt("the last merge to main", last_merge)
    snapshot["main_sha"] = attempt(
        "main's head", lambda: run("api", f"repos/{repo}/commits/main", "--jq", ".sha").strip() or None
    )

    def queue() -> list[QueueEntry]:
        data = json.loads(
            run("api", "graphql", "-f", f"query={QUEUE_QUERY}", "-f", f"owner={owner}", "-f", f"name={name}")
        )
        nodes = data["data"]["repository"]["mergeQueue"]["entries"]["nodes"]
        parsed: list[QueueEntry] = [
            {
                "position": int(node["position"]),
                "state": str(node["state"]),
                "enqueued": str(node["enqueuedAt"]),
                "number": int(node["pullRequest"]["number"]),
                "title": str(node["pullRequest"]["title"]),
            }
            for node in nodes
        ]
        return sorted(parsed, key=lambda entry: entry["position"])

    snapshot["queue"] = attempt("the merge queue", queue)
    snapshot["main_runs"] = attempt(
        "main's builds",
        lambda: [
            build
            for build in runs_of(
                json.loads(
                    run(
                        "run",
                        "list",
                        "-R",
                        repo,
                        "--workflow",
                        MAIN_WORKFLOW,
                        "--branch",
                        "main",
                        "--limit",
                        "20",
                        "--json",
                        RUN_FIELDS,
                    )
                )
            )
            if build["event"] in MAIN_EVENTS
        ],
    )
    snapshot["queue_runs"] = attempt(
        "the merge-group runs",
        lambda: runs_of(
            json.loads(run("run", "list", "-R", repo, "--event", "merge_group", "--limit", "100", "--json", RUN_FIELDS))
        ),
    )
    snapshot["active_runs"] = attempt(
        "the running and waiting runs",
        lambda: runs_of(
            json.loads(
                run("run", "list", "-R", repo, "--status", "in_progress", "--limit", "100", "--json", RUN_FIELDS)
            )
            + json.loads(run("run", "list", "-R", repo, "--status", "queued", "--limit", "100", "--json", RUN_FIELDS))
        ),
    )
    snapshot["open_prs"] = attempt(
        "the open pull requests",
        lambda: [
            {
                "number": int(pr["number"]),
                "title": str(pr["title"]),
                "branch": str(pr["headRefName"]),
                "base": str(pr["baseRefName"]),
                "draft": bool(pr["isDraft"]),
                "auto_merge": pr["autoMergeRequest"] is not None,
            }
            for pr in json.loads(
                run(
                    "pr",
                    "list",
                    "-R",
                    repo,
                    "--state",
                    "open",
                    "--limit",
                    "200",
                    "--json",
                    "number,title,headRefName,baseRefName,isDraft,autoMergeRequest",
                )
            )
        ],
    )

    def _as_job(raw: object) -> JobInfo:
        if not isinstance(raw, dict):
            raise TypeError(f"expected job JSON object, got {type(raw).__name__}")
        raw_labels = raw.get("labels")
        labels = [str(label) for label in raw_labels] if isinstance(raw_labels, list) else []
        conclusion = raw.get("conclusion")
        runner = raw.get("runner")
        return {
            "name": str(raw.get("name", "")),
            "status": str(raw.get("status", "")),
            "conclusion": str(conclusion) if conclusion is not None else None,
            "labels": labels,
            "runner": str(runner) if runner is not None else None,
        }

    def read_jobs(run_id: int) -> list[JobInfo] | None:
        jobs = attempt(
            f"the jobs of run {run_id}",
            lambda: [
                _as_job(json.loads(line))
                for line in run(
                    "api",
                    f"repos/{repo}/actions/runs/{run_id}/jobs?per_page=100&filter=latest",
                    "--paginate",
                    "--jq",
                    ".jobs[] | {name, status, conclusion, labels, runner: .runner_name}",
                ).splitlines()
                if line.strip()
            ],
        )
        if jobs is not None:
            snapshot["jobs"][run_id] = jobs
        return jobs

    # A failed build of main is read before it is believed: one whose jobs found no runner gives no answer, and
    # the build before it then speaks for main. One whose jobs can't be read says nothing about main either way.
    for _ in snapshot["main_runs"] or []:
        broken = red_run(snapshot["main_runs"], snapshot["jobs"])
        if not broken or broken["id"] in snapshot["jobs"]:
            break
        if read_jobs(broken["id"]) is None:
            snapshot["main_runs"] = None
            break

    wanted = {item["id"]: item for item in snapshot["active_runs"] or []}
    for _, found, _, _ in entries(snapshot):
        if found:
            wanted[found["id"]] = found
    queued = {entry["number"] for entry in snapshot["queue"] or []}
    for pr in snapshot["open_prs"] or []:
        found = latest_run(pr["number"], snapshot["queue_runs"] or [])
        if (
            pr["number"] not in queued
            and not pr["auto_merge"]
            and not pr["draft"]
            and found
            and found["status"] == "completed"
            and found.get("conclusion") in FAILED
        ):
            wanted[found["id"]] = found
    for run_id in sorted(set(wanted) - set(snapshot["jobs"])):
        read_jobs(run_id)

    # Unread, a daily workflow is only not started: the queue's verdict doesn't need it.
    daily_runs: dict[str, list[RunInfo] | None] = {}
    for workflow in DAILY:
        try:
            daily_runs[workflow] = runs_of(
                json.loads(
                    run(
                        "run",
                        "list",
                        "-R",
                        repo,
                        "--workflow",
                        workflow,
                        "--branch",
                        "main",
                        "--limit",
                        "100" if workflow == "bundle.yml" else "5",
                        "--json",
                        RUN_FIELDS,
                    )
                )
            )
        except (GhError, ValueError, KeyError, TypeError):
            daily_runs[workflow] = None
    snapshot["daily"] = daily_runs
    return snapshot


def actions_status() -> str | None:
    """GitHub's own word on Actions ("operational", "major_outage"), or None when its status page can't be read."""
    try:
        with urllib.request.urlopen(STATUS_URL, timeout=10) as answer:
            parts = json.load(answer)["components"]
        found = next((part["status"] for part in parts if part["name"] == "Actions"), None)
        return str(found) if found is not None else None
    except (OSError, ValueError, KeyError, TypeError):
        return None


def issue_body(verdict: Verdict) -> str:
    return (
        f"**{verdict.kind}**: {verdict.reason}.\n\nNext: {verdict.action}.\n\n"
        "Queue watch (`queue-watch.yml`) reads the queue after every Studio checks run, comments here when the "
        "verdict changes and closes this issue when main is green and the queue moves again. Read it now with "
        "`python3 factory/release/queue_status.py`.\n"
    )


def issue_commands(verdict: Verdict, open_issues: Sequence[IssueInfo], run_url: str) -> list[tuple[str, ...]]:
    """The gh commands that keep one open "Merge queue: <verdict>" issue in step with `verdict`."""
    issue = next((issue for issue in open_issues if issue["title"].startswith(ISSUE_PREFIX)), None)
    if verdict.kind == "unreadable":
        return []
    if verdict.kind not in ALARMS:
        if issue is None:
            return []
        return [
            (
                "issue",
                "close",
                str(issue["number"]),
                "--comment",
                f"Main is green and the queue is {verdict.kind} again: {verdict.reason}. {run_url}",
            )
        ]
    title, body = ISSUE_PREFIX + verdict.kind, issue_body(verdict)
    if issue is None:
        return [("issue", "create", "--title", title, "--body", body)]
    if issue["title"] == title and issue["body"].strip() == body.strip():
        return []
    # The comment notifies and the body records what was notified, so a comment that fails is sent by the next run.
    return [
        ("issue", "comment", str(issue["number"]), "--body", f"{verdict_line(verdict)}\n\n{run_url}"),
        ("issue", "edit", str(issue["number"]), "--title", title, "--body", body),
    ]


def keep_issue(verdict: Verdict, repo: str, run_url: str, dry_run: bool, run: GhRunner = gh) -> None:
    issues = json.loads(
        run("issue", "list", "-R", repo, "--state", "open", "--limit", "1000", "--json", "number,title,body")
    )
    for command in issue_commands(verdict, issues, run_url):
        command = (*command[:2], "-R", repo, *command[2:])
        if dry_run:
            print("Would run: " + shlex.join(["gh", *command]))
        else:
            run(*command)


def dispatch(
    workflow: str,
    inputs: Sequence[str],
    what: str,
    snapshot: Snapshot,
    repo: str,
    dry_run: bool,
    run: GhRunner = gh,
    wait: Callable[[float], None] = time.sleep,
) -> bool:
    """Starts `workflow` on main with `inputs` and waits until GitHub lists the run, which the next reading must find.
    False when it couldn't be started, or never appeared."""
    command = ("workflow", "run", workflow, "-R", repo, "--ref", "main", *inputs)
    if dry_run:
        print("Would run: " + shlex.join(["gh", *command]))
        return True
    try:
        run(*command)
        for _ in range(BUILD_LISTED_TRIES):
            wait(BUILD_LISTED_SECONDS)
            newest = json.loads(
                run(
                    "run",
                    "list",
                    "-R",
                    repo,
                    "--workflow",
                    workflow,
                    "--branch",
                    "main",
                    "--event",
                    "workflow_dispatch",
                    "--limit",
                    "1",
                    "--json",
                    "createdAt",
                )
            )
            if newest and parse_time(newest[0]["createdAt"]) >= snapshot["now"]:
                print(f"Started {what}.")
                return True
    except (GhError, ValueError, KeyError, TypeError) as error:
        print(f"Couldn't start {what}: {error}", file=sys.stderr)
        return False
    print(
        f"Started {what}, but GitHub lists no such run {BUILD_LISTED_TRIES * BUILD_LISTED_SECONDS} seconds "
        "later: the next reading may start another.",
        file=sys.stderr,
    )
    return False


def start_main_build(
    snapshot: Snapshot,
    repo: str,
    dry_run: bool,
    run: GhRunner = gh,
    wait: Callable[[float], None] = time.sleep,
) -> bool:
    """Starts main's build if it is due. False only when it was due and couldn't be started, or never appeared."""
    if not main_build_due(snapshot):
        return True
    main_sha = snapshot.get("main_sha") or ""
    return dispatch(MAIN_WORKFLOW, (), f"main's build of {main_sha[:8]}", snapshot, repo, dry_run, run, wait)


def start_daily(
    snapshot: Snapshot,
    repo: str,
    dry_run: bool,
    run: GhRunner = gh,
    wait: Callable[[float], None] = time.sleep,
) -> bool:
    """Starts each daily workflow that is due. False when one was due and couldn't be started, or never appeared."""
    started = True
    daily_map = snapshot.get("daily") or {}
    for workflow in daily_due(snapshot):
        runs = daily_map[workflow]
        assert runs
        newest = latest_daily(workflow, runs)
        assert newest is not None
        hours = minutes_since(parse_time(newest["created"]), snapshot["now"]) // 60
        what = f"{workflow}, whose newest daily check on main started {hours} hours ago"
        started = dispatch(workflow, DAILY[workflow], what, snapshot, repo, dry_run, run, wait) and started
    return started


# Two pull requests that conflict are otherwise found when the first lands: the queue puts the second out and its
# build starts again. Found while both are open, the later one's author resolves it in advance.
REMOTE = "origin"
# Outside refs/heads and refs/remotes, so no branch listing shows the fetched heads.
FETCHED = "refs/queue-watch/"
CONFLICT_MARKER = "<!-- queue-watch: conflicts -->"
# How comment_body() names each pull request that lands first.
EARLIER = re.compile(r"conflicts with #(\d+)\*\*")


class GitError(RuntimeError):
    pass


def git(*args: str, ok: Collection[int] = (0,)) -> tuple[int, str]:
    """(exit code, output) of git in the current directory. An exit code outside `ok` is a GitError."""
    try:
        done = subprocess.run(
            ["git", *args],
            check=False,
            capture_output=True,
            text=True,
            timeout=180,
            env={**os.environ, "GIT_TERMINAL_PROMPT": "0"},
        )
    except (OSError, subprocess.TimeoutExpired) as error:
        raise GitError(f"git {args[0]}: {error}") from error
    if done.returncode not in ok:
        raise GitError(f"git {args[0]}: {done.stderr.strip() or 'exit ' + str(done.returncode)}")
    return done.returncode, done.stdout


def merge_tree(ours: str, theirs: str, base: str | None = None, run: GitRunner = git) -> tuple[str, list[str]]:
    """(tree, conflicting paths) of merging `theirs` into `ours`; no paths when it merges cleanly. Given `base`, the
    two may be trees, each merged from it."""
    code, out = run(
        "merge-tree",
        "--write-tree",
        "--name-only",
        "--no-messages",
        "-z",
        *([f"--merge-base={base}"] if base else []),
        ours,
        theirs,
        ok=(0, 1),
    )
    parts = [part for part in out.split("\0") if part]
    if not parts:
        # It exits 1 for a conflict and for a merge it refused, which writes no tree.
        raise GitError(f"git merge-tree: couldn't merge {theirs} into {ours}")
    return parts[0], parts[1:] if code else []


def changed(base: str, tree: str, run: GitRunner = git) -> set[str]:
    """The paths `tree` changes from `base`, both of a rename's."""
    return {
        path for path in run("diff-tree", "-r", "--name-only", "--no-renames", "-z", base, tree)[1].split("\0") if path
    }


def overlapping(changes: Mapping[int, set[str]]) -> list[tuple[int, int]]:
    """The pairs of pull requests, {number: paths changed}, where one changes a path that the other changes too, or
    changes as a directory: only these can conflict."""
    reach = {
        number: paths
        | {"/".join(parts[:i]) for parts in (path.split("/") for path in paths) for i in range(1, len(parts))}
        for number, paths in changes.items()
    }
    numbers = sorted(changes)
    return [
        (a, b)
        for i, a in enumerate(numbers)
        for b in numbers[i + 1 :]
        if changes[a] & reach[b] or changes[b] & reach[a]
    ]


def goes_first(a: PrInfo, b: PrInfo, positions: Mapping[int, int]) -> tuple[PrInfo, PrInfo, str]:
    """(first, later, why) of two pull requests that conflict, `positions` being the merge queue's {number: position}:
    one in the queue lands first (the one ahead, when both are), then one with auto-merge on, then the older. The
    later takes the conflict in."""

    def rank(pr: PrInfo) -> tuple[int, int]:
        if pr["number"] in positions:
            return 0, positions[pr["number"]]
        return (1 if pr["auto_merge"] else 2), pr["number"]

    first, later = sorted((a, b), key=rank)
    kind, both = rank(first)[0], rank(first)[0] == rank(later)[0]
    why = {
        0: "it is ahead in the merge queue" if both else "it is in the merge queue",
        1: "auto-merge is on for both and it is older" if both else "auto-merge is on for it",
        2: "it is older",
    }[kind]
    return first, later, why


def find_conflicts(snapshot: Snapshot, run: GitRunner = git) -> ConflictReport:
    """Which open, ready pull requests into main conflict with each other, each merged onto main first so that a
    branch behind main isn't blamed for main's own changes: {"pairs": [Conflict], "with_main": [numbers of those
    that conflict with main itself], "checked": [numbers of those merged onto main cleanly, every pair of which was
    tried], "unread": None, or why they couldn't be paired}."""
    if snapshot["open_prs"] is None:
        return {"pairs": None, "with_main": None, "checked": [], "unread": "the open pull requests are unread"}
    if snapshot["queue"] is None:
        return {
            "pairs": None,
            "with_main": None,
            "checked": [],
            "unread": "the merge queue is unread, so which of two lands first isn't known",
        }
    ready = {pr["number"]: pr for pr in snapshot["open_prs"] if pr.get("base") == "main" and not pr["draft"]}
    pairs: list[Conflict] = []
    with_main: list[int] = []
    trees: dict[int, str] = {}
    changes: dict[int, set[str]] = {}
    try:
        # A checkout made by actions/checkout has one commit of main; merge-tree needs the merge bases.
        shallow = run("rev-parse", "--is-shallow-repository")[1].strip() == "true"
        run(
            "fetch",
            "--quiet",
            "--no-tags",
            *(["--unshallow"] if shallow else []),
            REMOTE,
            f"+refs/heads/main:{FETCHED}main",
            *(f"+refs/pull/{n}/head:{FETCHED}pull/{n}" for n in sorted(ready)),
        )
        main = FETCHED + "main"
        for number in sorted(ready):
            tree, paths = merge_tree(main, f"{FETCHED}pull/{number}", run=run)
            if paths:
                with_main.append(number)
            else:
                trees[number], changes[number] = tree, changed(main, tree, run)
        positions = {entry["number"]: entry["position"] for entry in snapshot["queue"]}
        for a, b in overlapping(changes):
            paths = merge_tree(trees[a], trees[b], base=main, run=run)[1]
            if paths:
                pairs.append(Conflict(*goes_first(ready[a], ready[b], positions), tuple(paths)))
    except (GitError, ValueError) as error:
        return {"pairs": None, "with_main": None, "checked": [], "unread": str(error)}
    return {"pairs": pairs, "with_main": with_main, "checked": sorted(trees), "unread": None}


def conflict_lines(found: ConflictReport | None) -> list[str]:
    if found is None:
        return []
    found_pairs = found["pairs"]
    if found["unread"] or found_pairs is None:
        return [f"Conflicts between pull requests: unread ({found['unread']})"]
    lines = [
        f"Conflicts between pull requests: none among {len(found['checked'])} merged onto main"
        if not found_pairs
        else "Conflicts between pull requests (the later takes it in):"
    ]
    lines += [
        f"  #{pair.later['number']} {pair.later['title'][:60].rstrip()}: after #{pair.first['number']} "
        f"({pair.why}), in {', '.join(pair.files)}"
        for pair in found_pairs
    ]
    if found["with_main"]:
        lines.append(
            "Conflicting with main (merge origin/main first): "
            + ", ".join(f"#{number}" for number in found["with_main"])
        )
    return lines


def comment_body(later: PrInfo, pairs: Sequence[Conflict]) -> str:
    """The comment kept on `later` while it conflicts with `pairs`' earlier pull requests."""
    firsts = [pair.first["number"] for pair in pairs]
    named = " and ".join(f"#{number}" for number in firsts)
    lines = [CONFLICT_MARKER]
    for pair in pairs:
        lines += [
            (
                f"**This pull request conflicts with #{pair.first['number']}**, which lands first: {pair.why}. "
                "Both change:"
            ),
            *(f"- `{path}`" for path in pair.files),
            "",
        ]
    trial = f"${{TMPDIR:-/tmp}}/pr-{later['number']}-trial"
    lines += [
        "This branch takes the conflict in. Either:",
        "",
        "1. **Resolve it now** in a scratch worktree, recording the resolution with rerere:",
        "",
        "   ```bash",
        f'   git fetch origin pull/{later["number"]}/head && git worktree add --detach "{trial}" FETCH_HEAD',
        f'   cd "{trial}"',
        *(
            f"   git fetch origin pull/{number}/head && git -c rerere.enabled=true merge FETCH_HEAD"
            for number in firsts
        ),
        "   ```",
        "",
        (
            "   Resolve, build and test what the conflict touches, and commit with "
            "`git -c rerere.enabled=true commit --no-edit`. Rerere keeps the resolution for every worktree of the "
            f"repository. Once {named} {'lands' if len(firsts) == 1 else 'land'}, run "
            "`git -c rerere.enabled=true merge origin/main` on this branch: it fills in the recorded resolution, "
            "so check those files, `git add` them and commit."
        ),
        f"2. **Or wait** for {named} to land, then merge `origin/main` into this branch and resolve it there.",
        "",
        (
            "Queue watch (`queue-watch.yml`) keeps this comment up to date and deletes it once these pull "
            "requests no longer conflict."
        ),
    ]
    return "\n".join(lines) + "\n"


def comment_commands(
    found: ConflictReport,
    existing: Mapping[int, Sequence[CommentInfo]],
    repo: str,
) -> list[tuple[str, ...]]:
    """The gh commands that keep one comment on each later pull request of a conflicting pair and none on a checked
    pull request that conflicts with nothing. `existing`: {number: [{"id", "body"}]}, the comments carrying
    CONFLICT_MARKER on the checked pull requests. One that wasn't checked (a draft, or one that conflicts with main
    or wasn't read) keeps its comment as it is, and so does one whose comment names a pull request that conflicts
    with main: until that one merges main, whether the two still conflict isn't known."""
    found_pairs = found["pairs"]
    with_main = found["with_main"]
    if found["unread"] or found_pairs is None or with_main is None:
        return []
    pairs: dict[int, list[Conflict]] = collections.defaultdict(list)
    for pair in found_pairs:
        pairs[pair.later["number"]].append(pair)
    commands: list[tuple[str, ...]] = []
    unknown = set(with_main)
    for number in found["checked"]:
        have = list(existing.get(number, ()))
        if have and {int(named) for named in EARLIER.findall(have[0]["body"])} & unknown:
            continue
        if number in pairs:
            body = comment_body(pairs[number][0].later, pairs[number])
            if not have:
                commands.append(("api", f"repos/{repo}/issues/{number}/comments", "-f", f"body={body}"))
            elif have[0]["body"].replace("\r\n", "\n").strip() != body.strip():
                commands.append(
                    ("api", "-X", "PATCH", f"repos/{repo}/issues/comments/{have[0]['id']}", "-f", f"body={body}")
                )
            have = have[1:]
        commands += [("api", "-X", "DELETE", f"repos/{repo}/issues/comments/{comment['id']}") for comment in have]
    return commands


def keep_conflict_comments(found: ConflictReport, repo: str, dry_run: bool, run: GhRunner = gh) -> bool:
    """Brings the comments on the checked pull requests in step with `found`. False when they couldn't be."""
    if found["unread"]:
        print(f"Couldn't pair the pull requests: {found['unread']}", file=sys.stderr)
        return False
    try:
        existing: dict[int, list[CommentInfo]] = {}
        for number in found["checked"]:
            rows = [
                json.loads(line)
                for line in run(
                    "api",
                    f"repos/{repo}/issues/{number}/comments",
                    "--paginate",
                    "--jq",
                    f'.[] | select(.body | startswith("{CONFLICT_MARKER}")) | {{id, body}}',
                ).splitlines()
                if line.strip()
            ]
            if rows:
                existing[number] = rows
        for command in comment_commands(found, existing, repo):
            if dry_run:
                print("Would run: " + shlex.join(["gh", *command]))
            else:
                run(*command)
    except (GhError, ValueError) as error:
        print(f"Couldn't keep the conflict comments: {error}", file=sys.stderr)
        return False
    return True


def report(snapshot: Snapshot, verdict: Verdict, lines: Sequence[str]) -> dict[str, object]:
    """What --json prints."""
    found: ConflictReport = snapshot.get("conflicts") or {
        "pairs": None,
        "with_main": None,
        "checked": [],
        "unread": "not paired",
    }
    found_pairs = found["pairs"]
    return {
        "verdict": verdict._asdict(),
        "exit": EXIT[verdict.kind],
        "conflicts": None
        if found_pairs is None
        else [
            {"first": pair.first["number"], "later": pair.later["number"], "why": pair.why, "files": list(pair.files)}
            for pair in found_pairs
        ],
        "conflicting_with_main": found["with_main"],
        "conflicts_unread": found["unread"],
        "unread": snapshot["unread"],
        "screen": lines,
    }


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--issue", action="store_true", help="open, update or close the merge-queue issue")
    parser.add_argument("--build-main", action="store_true", help="start main's build when it is due")
    parser.add_argument(
        "--start-daily", action="store_true", help="start each daily workflow whose newest run on main is a day old"
    )
    parser.add_argument(
        "--comment-conflicts",
        action="store_true",
        help="keep the comment on each pull request that conflicts with one landing first",
    )
    parser.add_argument("--json", action="store_true", help="print the verdict, the conflicts and the screen as JSON")
    parser.add_argument("--dry-run", action="store_true", help="print the issue, build and comment commands only")
    args = parser.parse_args(argv)
    repo = repository()
    snapshot = read(repo, datetime.datetime.now(datetime.timezone.utc))
    snapshot["actions"] = actions_status()
    conflicts = find_conflicts(snapshot)
    snapshot["conflicts"] = conflicts
    verdict = assess(snapshot)
    lines = screen(snapshot, verdict)
    text = "\n".join(lines)
    print(json.dumps(report(snapshot, verdict, lines), indent=2) if args.json else text)
    if os.environ.get("GITHUB_STEP_SUMMARY"):
        with open(os.environ["GITHUB_STEP_SUMMARY"], "a") as stream:
            stream.write(f"```\n{text}\n```\n")
    # What the actions print would follow the JSON document and spoil it.
    with contextlib.redirect_stdout(sys.stderr) if args.json else contextlib.nullcontext():
        built = start_main_build(snapshot, repo, args.dry_run) if args.build_main else True
        built = (start_daily(snapshot, repo, args.dry_run) if args.start_daily else True) and built
        commented = keep_conflict_comments(conflicts, repo, args.dry_run) if args.comment_conflicts else True
        if not args.issue:
            return EXIT[verdict.kind] if built and commented else 2
        run_url = (
            f"{os.environ.get('GITHUB_SERVER_URL', 'https://github.com')}/{repo}/actions/runs/"
            f"{os.environ.get('GITHUB_RUN_ID', 'local')}"
        )
        try:
            keep_issue(verdict, repo, run_url, args.dry_run)
        except (GhError, ValueError) as error:
            print(f"Couldn't keep the merge-queue issue: {error}", file=sys.stderr)
            return 2
        return 2 if verdict.kind == "unreadable" or not built or not commented else 0


if __name__ == "__main__":
    sys.exit(main())
