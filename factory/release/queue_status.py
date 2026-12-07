"""Read the merge queue into main in one screen, ending with what it needs from someone.

    python3 factory/release/queue_status.py [--issue [--dry-run]]

Prints the minutes since the last merge to main; each queue entry with its merge-group run's jobs
still waiting or running per platform and the names of any that failed; open pull requests the
queue ejected; and who holds the runners now. The last line is the verdict and the next action:
moving, waiting on runners, stalled (pull requests queued and no merge for STALL_MINUTES) or
failing (a queue entry's run failed, or a pull request was ejected). A verdict that gh couldn't
read enough for is "unreadable", never "moving".

Exits 0 when the queue is moving or waiting on runners, 1 when it is stalled or failing, 2 when it
couldn't be read. --issue keeps one open "Merge queue: <verdict>" issue for a stalled or failing
queue (queue-watch.yml): opens it, comments when the verdict changes, closes it when the queue
moves again, and then exits 0, so the alarm is the issue rather than a failed run every quarter
hour. --dry-run prints those issue commands instead of running them.

Every read goes through gh (GH_REPO, else studio.json's repository). Python 3.9, standard library.
"""
import argparse
import collections
import datetime
import json
import os
import re
import shlex
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
STALL_MINUTES = 60
# A queue entry's run is created after the entry; an older run on its branch is an earlier attempt.
RUN_SLACK = datetime.timedelta(minutes=1)
QUEUE_BRANCH = re.compile(r"gh-readonly-queue/main/pr-(\d+)-")
FAILED = {"failure", "timed_out", "startup_failure"}
RUNNING = {"in_progress"}
WAITING = {"queued", "waiting", "pending", "requested"}
GATE = "Studio PR checks"
PLATFORMS = (("macos", "macOS"), ("windows", "Windows"), ("ubuntu", "Linux"))
ISSUE_PREFIX = "Merge queue: "
ALARMS = {"stalled", "failing"}
# A pull request's own run can be built against an older main, so it doesn't prove the branch against the
# shared-kit APIs and repo rules that pull requests ahead of it in the queue changed.
PROVE = ("run `python3 -m unittest discover -s factory/quality` and build the product (the pull request's own run "
         "doesn't prove the branch against current main)")
EXIT = {"moving": 0, "waiting on runners": 0, "stalled": 1, "failing": 1, "unreadable": 2}

Verdict = collections.namedtuple("Verdict", "kind reason action")


def parse_time(text):
    return datetime.datetime.fromisoformat(text.replace("Z", "+00:00"))


def platform(labels):
    for prefix, name in PLATFORMS:
        if any(label.startswith(prefix) for label in labels):
            return name
    return labels[0] if labels else "unlabelled"


def pr_of(branch):
    match = QUEUE_BRANCH.match(branch or "")
    return int(match[1]) if match else None


def latest_run(number, runs, since=None):
    """The newest merge-group run for pull request `number`, created no earlier than `since` less RUN_SLACK."""
    mine = [run for run in runs if pr_of(run["branch"]) == number
            and (since is None or parse_time(run["created"]) >= since - RUN_SLACK)]
    return max(mine, key=lambda run: run["created"], default=None)


def failed_jobs(jobs):
    """Failed jobs' names in the order the run lists them, the gate last: it fails because another did."""
    names = [job["name"] for job in jobs if job.get("conclusion") in FAILED]
    return sorted(names, key=lambda name: name == GATE)


def run_failed(run, jobs):
    """The failed jobs' names, or [] if nothing failed. A run that failed without a failed job reads as ["the run"]."""
    names = failed_jobs(jobs or [])
    if not names and run["status"] == "completed" and run.get("conclusion") in FAILED:
        return ["the run"]
    return names


def tally(jobs):
    """{platform: [running, waiting]} over jobs that haven't finished."""
    counts = collections.defaultdict(lambda: [0, 0])
    for job in jobs:
        if job["status"] in RUNNING:
            counts[platform(job["labels"])][0] += 1
        elif job["status"] in WAITING:
            counts[platform(job["labels"])][1] += 1
    return dict(counts)


def describe(counts):
    return ", ".join(f"{name} {running} running, {waiting} waiting"
                     for name, (running, waiting) in sorted(counts.items())) or "no jobs waiting or running"


def minutes_since(then, now):
    return int((now - then).total_seconds() // 60)


def entries(snapshot):
    """Each queue entry with its run (or None), that run's jobs (None if unread) and failed job names."""
    rows = []
    for entry in snapshot["queue"] or []:
        run = latest_run(entry["number"], snapshot["queue_runs"] or [], parse_time(entry["enqueued"]))
        jobs = snapshot["jobs"].get(run["id"]) if run else None
        failed = run_failed(run, jobs) if run else []
        rows.append((entry, run, jobs, failed))
    return rows


def ejected(snapshot):
    """Open pull requests out of the queue with auto-merge off whose newest merge-group run failed:
    (pull request, first failed job's name). Drafts are parked on purpose."""
    if snapshot["queue"] is None or snapshot["queue_runs"] is None or snapshot["open_prs"] is None:
        return None
    queued = {entry["number"] for entry in snapshot["queue"]}
    found = []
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


def holders(snapshot):
    """{platform: {"merge queue"|"pull request"|event: [running, waiting]}} over every active run, and
    {platform: pull-request branches with a job running there}."""
    held = collections.defaultdict(lambda: collections.defaultdict(lambda: [0, 0]))
    branches = collections.defaultdict(list)
    for run in snapshot["active_runs"] or []:
        jobs = snapshot["jobs"].get(run["id"]) or []
        kind = {"merge_group": "merge queue", "pull_request": "pull request"}.get(run["event"], run["event"])
        for name, (running, waiting) in tally(jobs).items():
            held[name][kind][0] += running
            held[name][kind][1] += waiting
            if kind == "pull request" and running and run["branch"] not in branches[name]:
                branches[name].append(run["branch"])
    return {name: dict(kinds) for name, kinds in held.items()}, dict(branches)


def assess(snapshot):
    """The verdict over plain data, with no network: `snapshot` is what read() returns."""
    now, queue = snapshot["now"], snapshot["queue"]
    failures = []
    if queue is not None and snapshot["queue_runs"] is not None:
        for entry, run, _, failed in entries(snapshot):
            if failed:
                failures.append(f"#{entry['number']} in the queue: its merge-group run failed at {failed[0]}")
            elif entry["state"] == "UNMERGEABLE":
                failures.append(f"#{entry['number']} in the queue is unmergeable")
    for pr, job in ejected(snapshot) or []:
        failures.append(f"#{pr['number']} was ejected from the queue (auto-merge is off): its merge-group run "
                        f"failed at {job}")
    last = snapshot["last_merge"]
    held, branches = holders(snapshot)
    starved = starving(snapshot, held, branches)
    stall = None
    if queue and last is not None and minutes_since(last, now) >= STALL_MINUTES:
        stall = (f"{len(queue)} pull request{'s' * (len(queue) != 1)} queued and nothing merged to main since "
                 f"{last:%Y-%m-%d %H:%M} UTC")
    if failures:
        return Verdict("failing", "; ".join(failures + ([stall] if stall else [])),
                       "a pull request is its author's until it is on main: read the failed job, merge origin/main, "
                       f"{PROVE}, fix, push and enable auto-merge again (an ejected pull request has auto-merge off "
                       "and nothing else says so)" + ("; with pull requests waiting, an hour without a merge is an "
                                                       "alarm: tell the owner" if stall else ""))
    if stall:
        action = (f"pull-request runs on {starved} hold runners the queue needs: tell the owner, whose call it is to "
                  "cancel them; don't re-run or push pull requests that build every product meanwhile" if starved
                  else "with pull requests waiting, an hour without a merge is an alarm: read the first entry's run "
                  "and tell the owner")
        return Verdict("stalled", stall, action)
    if snapshot["unread"]:
        return Verdict("unreadable", "couldn't read " + "; ".join(snapshot["unread"]),
                       "check gh auth status and run this again; until it reads, the queue's state is unknown")
    if starved:
        return Verdict("waiting on runners", f"pull-request runs on {starved} hold macOS or other runners the "
                       "queue's jobs wait for", "don't re-run or push pull requests that build every product until "
                       "the queue drains; cancelling or re-running another agent's run is the owner's call")
    if not queue:
        return Verdict("moving", "the queue is empty", f"before enabling auto-merge, merge origin/main, {PROVE}")
    return Verdict("moving", f"{len(queue)} queued, last merge {minutes_since(last, now)} minutes ago",
                   "a pull request is its author's until it is on main: run this again when notified, and before "
                   f"enabling auto-merge on another, merge origin/main, {PROVE}")

def starving(snapshot, held, branches):
    """The pull-request branches running jobs on a platform where a queue entry's jobs wait, or ""."""
    names = []
    for _, run, jobs, _ in entries(snapshot):
        for name, (_, waiting) in tally(jobs or []).items():
            if waiting and held.get(name, {}).get("pull request", [0, 0])[0]:
                names += [branch for branch in branches.get(name, []) if branch not in names]
    return ", ".join(names)


def screen(snapshot, verdict):
    now, last = snapshot["now"], snapshot["last_merge"]
    lines = [f"Last merge to main: {minutes_since(last, now)} minutes ago ({last:%H:%M} UTC)" if last
             else "Last merge to main: unread"]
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
    for what in snapshot["unread"]:
        lines.append(f"Couldn't read {what}")
    lines.append(verdict_line(verdict))
    return lines


def verdict_line(verdict):
    return f"Verdict: {verdict.kind}: {verdict.reason}. Next: {verdict.action}."


class GhError(RuntimeError):
    pass


def gh(*args):
    try:
        done = subprocess.run(["gh", *args], capture_output=True, text=True, timeout=60)
    except (OSError, subprocess.TimeoutExpired) as error:
        raise GhError(f"gh {args[0]}: {error}") from error
    if done.returncode:
        raise GhError(f"gh {' '.join(args[:2])}: {done.stderr.strip() or 'exit ' + str(done.returncode)}")
    return done.stdout


def repository():
    if os.environ.get("GH_REPO"):
        return os.environ["GH_REPO"]
    url = json.loads((ROOT / "studio.json").read_text())["repository"]
    return "/".join(url.rstrip("/").split("/")[-2:])


QUEUE_QUERY = """query($owner: String!, $name: String!) {
  repository(owner: $owner, name: $name) {
    mergeQueue(branch: "main") {
      entries(first: 100) { nodes { position state enqueuedAt pullRequest { number title } } }
    }
  }
}"""
RUN_FIELDS = "databaseId,event,status,conclusion,headBranch,createdAt"


def runs_of(rows):
    return [{"id": row["databaseId"], "event": row["event"], "status": row["status"], "conclusion": row["conclusion"],
             "branch": row["headBranch"], "created": row["createdAt"]} for row in rows]


def read(repo, now, run=gh):
    """Everything assess() needs, read with gh. What can't be read is None and named in "unread"."""
    owner, name = repo.split("/")
    snapshot = {"now": now, "last_merge": None, "queue": None, "queue_runs": None, "active_runs": None,
                "open_prs": None, "jobs": {}, "unread": []}

    def attempt(what, read_it):
        try:
            return read_it()
        except (GhError, ValueError, KeyError, TypeError) as error:
            snapshot["unread"].append(f"{what} ({error})")
            return None

    snapshot["last_merge"] = attempt("the last merge to main", lambda: parse_time(
        json.loads(run("api", f"repos/{repo}/commits/main"))["commit"]["committer"]["date"]))

    def queue():
        data = json.loads(run("api", "graphql", "-f", f"query={QUEUE_QUERY}", "-f", f"owner={owner}",
                              "-f", f"name={name}"))
        nodes = data["data"]["repository"]["mergeQueue"]["entries"]["nodes"]
        return sorted(({"position": node["position"], "state": node["state"], "enqueued": node["enqueuedAt"],
                        "number": node["pullRequest"]["number"], "title": node["pullRequest"]["title"]}
                       for node in nodes), key=lambda entry: entry["position"])

    snapshot["queue"] = attempt("the merge queue", queue)
    snapshot["queue_runs"] = attempt("the merge-group runs", lambda: runs_of(json.loads(run(
        "run", "list", "-R", repo, "--event", "merge_group", "--limit", "100", "--json", RUN_FIELDS))))
    snapshot["active_runs"] = attempt("the running and waiting runs", lambda: runs_of(
        json.loads(run("run", "list", "-R", repo, "--status", "in_progress", "--limit", "100", "--json", RUN_FIELDS)) +
        json.loads(run("run", "list", "-R", repo, "--status", "queued", "--limit", "100", "--json", RUN_FIELDS))))
    snapshot["open_prs"] = attempt("the open pull requests", lambda: [
        {"number": pr["number"], "title": pr["title"], "branch": pr["headRefName"], "draft": pr["isDraft"],
         "auto_merge": pr["autoMergeRequest"] is not None}
        for pr in json.loads(run("pr", "list", "-R", repo, "--state", "open", "--limit", "200", "--json",
                                 "number,title,headRefName,isDraft,autoMergeRequest"))])

    wanted = {item["id"]: item for item in snapshot["active_runs"] or []}
    for _, found, _, _ in entries(snapshot):
        if found:
            wanted[found["id"]] = found
    queued = {entry["number"] for entry in snapshot["queue"] or []}
    for pr in snapshot["open_prs"] or []:
        found = latest_run(pr["number"], snapshot["queue_runs"] or [])
        if pr["number"] not in queued and not pr["auto_merge"] and found and found["status"] == "completed" \
                and found.get("conclusion") in FAILED:
            wanted[found["id"]] = found
    for run_id in sorted(wanted):
        jobs = attempt(f"the jobs of run {run_id}", lambda: [
            json.loads(line) for line in run(
                "api", f"repos/{repo}/actions/runs/{run_id}/jobs?per_page=100&filter=latest", "--paginate",
                "--jq", ".jobs[] | {name, status, conclusion, labels}").splitlines() if line.strip()])
        if jobs is not None:
            snapshot["jobs"][run_id] = jobs
    return snapshot


def issue_body(verdict):
    return (f"**{verdict.kind}**: {verdict.reason}.\n\nNext: {verdict.action}.\n\n"
            "Queue watch (`queue-watch.yml`) reads the queue every 15 minutes, comments here when the verdict "
            "changes and closes this issue when the queue moves again. Read it now with "
            "`python3 factory/release/queue_status.py`.\n")


def issue_commands(verdict, open_issues, run_url):
    """The gh commands that keep one open "Merge queue: <verdict>" issue in step with `verdict`."""
    issue = next((issue for issue in open_issues if issue["title"].startswith(ISSUE_PREFIX)), None)
    if verdict.kind == "unreadable":
        return []
    if verdict.kind not in ALARMS:
        if issue is None:
            return []
        return [("issue", "close", str(issue["number"]), "--comment",
                 f"The queue is {verdict.kind} again: {verdict.reason}. {run_url}")]
    title, body = ISSUE_PREFIX + verdict.kind, issue_body(verdict)
    if issue is None:
        return [("issue", "create", "--title", title, "--body", body)]
    if issue["title"] == title and issue["body"].strip() == body.strip():
        return []
    return [("issue", "edit", str(issue["number"]), "--title", title, "--body", body),
            ("issue", "comment", str(issue["number"]), "--body", f"{verdict_line(verdict)}\n\n{run_url}")]


def keep_issue(verdict, repo, run_url, dry_run, run=gh):
    issues = json.loads(run("issue", "list", "-R", repo, "--state", "open", "--limit", "1000",
                            "--json", "number,title,body"))
    for command in issue_commands(verdict, issues, run_url):
        command = (*command[:2], "-R", repo, *command[2:])
        if dry_run:
            print("Would run: " + shlex.join(["gh", *command]))
        else:
            run(*command)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--issue", action="store_true", help="open, update or close the merge-queue issue")
    parser.add_argument("--dry-run", action="store_true", help="with --issue, print the issue commands only")
    args = parser.parse_args(argv)
    repo = repository()
    snapshot = read(repo, datetime.datetime.now(datetime.timezone.utc))
    verdict = assess(snapshot)
    text = "\n".join(screen(snapshot, verdict))
    print(text)
    if os.environ.get("GITHUB_STEP_SUMMARY"):
        with open(os.environ["GITHUB_STEP_SUMMARY"], "a") as stream:
            stream.write(f"```\n{text}\n```\n")
    if not args.issue:
        return EXIT[verdict.kind]
    run_url = (f"{os.environ.get('GITHUB_SERVER_URL', 'https://github.com')}/{repo}/actions/runs/"
               f"{os.environ.get('GITHUB_RUN_ID', 'local')}")
    try:
        keep_issue(verdict, repo, run_url, args.dry_run)
    except (GhError, ValueError) as error:
        print(f"Couldn't keep the merge-queue issue: {error}", file=sys.stderr)
        return 2
    return 2 if verdict.kind == "unreadable" else 0


if __name__ == "__main__":
    sys.exit(main())
