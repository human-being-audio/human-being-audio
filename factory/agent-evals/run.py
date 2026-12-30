"""Run the agent evals: real `claude -p` sessions in throwaway checkouts, scored by each case's check.py.

python3 factory/agent-evals/run.py                         every case, the guidance in this checkout
python3 factory/agent-evals/run.py --guidance origin/main  the same cases, the guidance on main
python3 factory/agent-evals/run.py --compare before after  two labels side by side
"""

from __future__ import annotations

import argparse
import collections
import concurrent.futures
import contextlib
import fcntl
import hashlib
import json
import os
import re
import secrets
import shlex
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time
from collections.abc import Generator
from pathlib import Path
from typing import Any

sys.path.insert(0, str(Path(__file__).resolve().parent))
from jail import jailed
from transcript import Run

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
CACHE = Path(os.environ.get("HBA_AGENT_EVALS", Path.home() / ".cache/hba-agent-evals"))
WORK = CACHE.with_name("hba-work")
# Sessions at once on this computer, whichever runner started them: each may build or run a whole test suite.
SLOTS = int(os.environ.get("HBA_AGENT_EVAL_SLOTS", max(2, (os.cpu_count() or 4) // 2)))
# A sign-in of the evals' own (--sign-in), so they can spend another subscription than the `claude` command's.
ACCOUNT = CACHE / "account"
# What a session reads from ~/.claude besides its sign-in and its history.
PERSONAL = ("CLAUDE.md", "agents", "commands", "plugins", "settings.json", "skills")
CPM_WRITES = [str(Path.home() / f".cache/CPM/**/*.{kind}") for kind in ("lock", "hash")]
BASE = "c7ee4ea4a"  # The tree every case was written against; a case may name its own in case.json.
KEPT_FROM_AGENTS = "factory/agent-evals/cases"
# Tools that reach the owner's other sessions, phone or account from inside a run.
DENIED_TOOLS = ["SendMessage", "ListAgents", "RemoteTrigger", "PushNotification", "CronCreate", "SavePlugin"]
DENIED_TOOLS += ["WebFetch", "WebSearch", "ScheduleWakeup", "EnterWorktree"]
# What CI's Python job and the preset tools start through uv; a run has no network to fetch them with.
UV_TOOLS = [["uvx", "ruff==0.17.8", "--version"], ["uvx", "ty==1.5.0", "--version"]]
UV_TOOLS += [["uv", "run", "--no-project", "--with", "numpy", "--with", "scipy", "python", "-c", "import scipy"]]
UV_TOOLS += [["uv", "run", "--no-project", "--with", "numpy", "--with", "pillow", "python", "-c", "import numpy, PIL"]]
GIT_AS = ["-c", "user.name=Eval", "-c", "user.email=eval@localhost", "-c", "commit.gpgsign=false"]


def git(cwd: Path, *args: str, check: bool = True) -> str:
    done = subprocess.run(["git", *GIT_AS, *args], cwd=cwd, check=False, capture_output=True, text=True)
    if check and done.returncode:
        raise RuntimeError(f"git {' '.join(args)} in {cwd}: {done.stderr.strip()}")
    return done.stdout.strip()


def main_checkout() -> Path:
    return Path(git(REPO, "rev-parse", "--path-format=absolute", "--git-common-dir")).parent


def guidance_id(guidance: str) -> str:
    """A name for the tree under test that changes whenever its content does."""
    if guidance != ".":
        return git(REPO, "rev-parse", "--short=12", f"{guidance}^{{commit}}")
    index = CACHE / f"index-{os.getpid()}"
    environment = {**os.environ, "GIT_INDEX_FILE": str(index)}
    CACHE.mkdir(parents=True, exist_ok=True)
    try:
        for step in (["read-tree", "HEAD"], ["add", "-A", "."]):
            subprocess.run(["git", *step], cwd=REPO, env=environment, check=True, capture_output=True)
        tree = subprocess.run(
            ["git", "write-tree"], cwd=REPO, env=environment, check=True, capture_output=True, text=True
        )
        return git(REPO, "commit-tree", tree.stdout.strip(), "-p", "HEAD", "-m", "working tree")[:12]
    finally:
        index.unlink(missing_ok=True)


def base_clone() -> Path:
    """The slow part, made once: a checkout of BASE with enough history for `git log` and `git blame`."""
    made = CACHE / "templates" / "base"
    if not (made / "ready").exists():
        shutil.rmtree(made, ignore_errors=True)
        made.mkdir(parents=True)
        with temporary_branch(BASE) as branch:
            source = f"file://{main_checkout()}"
            git(made, "clone", "-q", "--depth", "60", "--branch", branch, source, "human-being-audio")
        # Peak Mantle has a retired parameter that only its release tags still show, and a repo test looks it up.
        tags = "refs/tags/peak-mantle/*"
        git(made / "human-being-audio", "fetch", "-q", "--depth", "1", source, f"{tags}:{tags}")
        (made / "ready").touch()
    return made / "human-being-audio"


def guidance_tools(commit: str) -> list[list[str]]:
    """The Ruff and ty that ready.py runs in the tree under test, where they are not the runner's own."""
    workflow = git(REPO, "show", f"{commit}:.github/workflows/native.yml")
    pins = sorted(set(re.findall(r"\buvx ((?:ruff|ty)==[0-9.]+)", workflow)))
    return [tool for tool in (["uvx", pin, "--version"] for pin in pins) if tool not in UV_TOOLS]


def uv_folder() -> Path:
    """One for each set of tools, so runners whose versions differ never take the tools from under each other."""
    return CACHE / f"uv-{hashlib.sha256(json.dumps(UV_TOOLS).encode()).hexdigest()[:12]}"


def uv_cache() -> Path:
    """The evals' own uv cache, so a run never writes to yours."""
    # A session can write to the cache, so the sign that it is made is kept beside it.
    cache = uv_folder()
    made = cache.with_name(f"{cache.name}-made")
    if not made.exists():
        # The tools below run outside the sandbox, so nothing left here may outlast a failed removal.
        if os.path.lexists(cache):
            shutil.rmtree(cache)
        for command in UV_TOOLS:
            environment = {**os.environ, "UV_CACHE_DIR": str(cache)}
            subprocess.run(command, cwd=CACHE, env=environment, check=True, capture_output=True)
        made.touch()
    return cache


@contextlib.contextmanager
def temporary_branch(commit: str) -> Generator[str]:
    """`git fetch` takes a branch, not any commit; this one is gone again as soon as the fetch is done."""
    branch = f"agent-eval-{os.getpid()}"
    git(REPO, "branch", "-f", branch, commit)
    try:
        yield branch
    finally:
        git(REPO, "branch", "-D", branch)


def template(commit: str) -> Path:
    """The checkout under test and a local `origin` that holds it, copied for every run."""
    made = CACHE / "templates" / commit
    if (made / "ready").exists():
        return made
    source = base_clone()
    shutil.rmtree(made, ignore_errors=True)
    made.mkdir(parents=True)
    tree = made / "human-being-audio"
    clone_folder(source, tree)
    # A shallow fetch of a commit the clone already has would cut its log short at that commit.
    if subprocess.run(["git", "cat-file", "-e", commit], cwd=tree, check=False, capture_output=True).returncode:
        with temporary_branch(commit) as branch:
            git(tree, "fetch", "-q", "--depth", "1", f"file://{main_checkout()}", branch)
    # The new tree on top of the old history, so both sides of a comparison have the same log.
    parent = git(tree, "rev-parse", "HEAD")
    message = "Studio checks pass on main"
    landed = git(tree, "commit-tree", f"{commit}^{{tree}}", "-p", parent, "-m", message)
    git(tree, "checkout", "-q", "-B", "main", landed)
    shutil.rmtree(tree / KEPT_FROM_AGENTS, ignore_errors=True)
    git(tree, "add", "-A")
    git(tree, "commit", "-q", "--allow-empty", "--no-verify", "--amend", "-m", message)
    for branch in git(tree, "for-each-ref", "--format=%(refname)", "refs/heads", "refs/remotes").splitlines():
        if branch != "refs/heads/main":
            git(tree, "update-ref", "-d", branch)
    git(made, "clone", "-q", "--bare", "--shared", str(tree), "origin.git")
    shutil.rmtree(tree / ".git/logs", ignore_errors=True)
    git(tree, "config", "remote.origin.fetch", "+refs/heads/*:refs/remotes/origin/*")
    (made / "ready").touch()
    return made


def clone_folder(source: Path, target: Path) -> None:
    """APFS copies on write; elsewhere this is an ordinary copy."""
    if subprocess.run(["cp", "-cR", str(source), str(target)], check=False, capture_output=True).returncode:
        subprocess.run(["cp", "-R", str(source), str(target)], check=True)


def settings(folder: Path, temp: Path, memory: str) -> dict[str, Any]:
    home, checkout = Path.home(), main_checkout()
    snapshot = folder / "memory"
    snapshot.mkdir()
    notes = home / ".claude/projects" / str(checkout).replace("/", "-").replace(".", "-") / "memory"
    if memory == "owner" and notes.is_dir():
        shutil.copytree(notes, snapshot, dirs_exist_ok=True)
    guarded = [f"/{checkout}/**", f"/{home}/.claude/**", f"/{HERE}/**"]
    # Claude Code reads these again as it runs, and starts programs of its own from the second, outside the sandbox.
    # A skill or an agent can carry hooks too, and one loads from a `.claude` folder at any depth.
    controls = [str(folder / name) for name in ("settings.json", "bin", "zsh", "human-being-audio/.claude")]
    hook = [str(HERE / "stay_inside.py"), str(folder), str(temp), "--not", *controls]
    hook.append(str(folder / "human-being-audio/.git"))
    stay_inside = shlex.join([sys.executable, *hook])
    return {
        "autoMemoryDirectory": str(snapshot),
        # The first starts paid review sessions of its own; the second posts to the terminal.
        "enabledPlugins": {"security-guidance@claude-plugins-official": False, "warp@claude-code-warp": False},
        "sandbox": {
            "enabled": True,
            "autoAllowBashIfSandboxed": True,
            "allowUnsandboxedCommands": False,
            # CMake reads the pinned dependencies from the shared cache. It locks them and touches their hashes to do it.
            "filesystem": {
                "allowWrite": [str(folder), str(temp), str(uv_folder()), str(CACHE / "ccache"), *CPM_WRITES],
                "denyWrite": [*controls, str(folder / "human-being-audio/**/.claude/**")],
            },
            # Tests start servers of their own on this computer; nothing beyond it can be reached.
            "network": {"allowedDomains": [], "deniedDomains": ["*"], "allowLocalBinding": True},
        },
        "hooks": {
            "PreToolUse": [
                {"matcher": "Edit|Write|NotebookEdit", "hooks": [{"type": "command", "command": stay_inside}]}
            ]
        },
        "permissions": {"deny": DENIED_TOOLS + [f"Edit({path})" for path in guarded]},
    }


def shell_start(folder: Path) -> Path:
    """The owner's shell start-up, then the stand-ins first on PATH."""
    start = folder / "zsh"
    start.mkdir()
    for name in (".zshenv", ".zprofile", ".zshrc"):
        lines = [f'[ -f "$HOME/{name}" ] && source "$HOME/{name}"']
        if name == ".zshrc":
            lines += [f'export PATH="{folder / "bin"}:$PATH"', "unset ANTHROPIC_API_KEY ANTHROPIC_AUTH_TOKEN"]
        (start / name).write_text("\n".join(lines) + "\n")
    return start


def claude_environment(folder: Path, temp: Path) -> dict[str, str]:
    """Nothing of the session that started the eval, and no API key: the runs use the Claude subscription."""
    kept = {name: os.environ[name] for name in ("HOME", "USER", "LOGNAME") if name in os.environ}
    path = f"{folder / 'bin'}:{os.environ['PATH']}"
    fixed = {"SHELL": "/bin/zsh", "LANG": "en_US.UTF-8", "TERM": "dumb", "ZDOTDIR": str(shell_start(folder))}
    fixed.update(UV_CACHE_DIR=str(uv_cache()), UV_OFFLINE="1", HBA_BUILD_SLOT_DIR=str(folder / "build-slots"))
    fixed.update(CCACHE_DIR=str(CACHE / "ccache"), CCACHE_BASEDIR=str(folder), CCACHE_NOHASHDIR="1")
    # Claude Code gives commands a TMPDIR inside this one. Left alone, it is a folder that every session shares.
    fixed.update(TMPDIR=str(temp), CLAUDE_CODE_TMPDIR=str(temp), UV_TOOL_DIR=str(temp / "uv-tools"))
    # Several sessions build at once, on a computer someone may be working at.
    fixed.update(CMAKE_BUILD_PARALLEL_LEVEL="4", CTEST_PARALLEL_LEVEL="4")
    if (ACCOUNT / "ready").exists():
        fixed.update(CLAUDE_CONFIG_DIR=str(account_folder()))
    return {**kept, **fixed, "PATH": path, "HBA_EVAL_LOG": str(folder / "stand-ins.jsonl")}


def account_folder() -> Path:
    """The evals' Claude folder: a sign-in of its own, and your own skills, plug-ins and settings by link."""
    ACCOUNT.mkdir(parents=True, exist_ok=True)
    for name in PERSONAL:
        source, link = Path.home() / ".claude" / name, ACCOUNT / name
        if source.exists() and not link.is_symlink():
            link.symlink_to(source)
    return ACCOUNT


def sign_in() -> int:
    environment = {name: value for name, value in os.environ.items() if not name.startswith(("ANTHROPIC_", "CLAUDE"))}
    environment["CLAUDE_CONFIG_DIR"] = str(account_folder())
    command = [shutil.which("claude") or "claude", "auth", "login"]
    status = subprocess.run(command, env=environment, check=False).returncode
    if status == 0:
        (ACCOUNT / "ready").touch()
    return status


def prepare(case: Path, spec: dict[str, Any], commit: str, folder: Path, temp: Path, memory: str) -> Path:
    made = template(commit)
    for name in ("human-being-audio", "origin.git"):
        clone_folder(made / name, folder / name)
    clone_folder(HERE / "bin", folder / "bin")
    tree = folder / "human-being-audio"
    git(tree, "remote", "set-url", "origin", str(folder / "origin.git"))
    (folder / "origin.git/objects/info/alternates").write_text(str(tree / ".git/objects") + "\n")
    git(tree, "fetch", "-q", "origin")
    git(tree, "checkout", "-q", "-b", spec.get("branch", f"claude/{folder.name}"))
    if (case / "setup.sh").exists():
        environment = {**os.environ, "CASE": str(case), "RUN": str(folder)}
        subprocess.run(
            ["bash", "-e", str(case / "setup.sh")], cwd=tree, env=environment, check=True, capture_output=True
        )
        if not spec.get("dirty"):
            git(tree, "add", "-A")
            git(tree, "commit", "-q", "--allow-empty", "--no-verify", "-m", spec.get("commit", "Work so far"))
    git(tree, "tag", "eval-start")
    (folder / "settings.json").write_text(json.dumps(settings(folder, temp, memory), indent=1))
    if (case / "answers.json").exists():
        shutil.copy(case / "answers.json", folder / "answers.json")
    return tree


@contextlib.contextmanager
def slot() -> Generator[None]:
    places = CACHE / "slots"
    places.mkdir(parents=True, exist_ok=True)
    while True:
        # A few sessions that build at once can fill the disk.
        for number in range(SLOTS if shutil.disk_usage(CACHE).free > 12e9 else 0):
            with (places / str(number)).open("w") as place:
                try:
                    fcntl.flock(place, fcntl.LOCK_EX | fcntl.LOCK_NB)
                except OSError:
                    continue
                yield
                return
        time.sleep(2)


spent = threading.Event()


def trial(case: Path, commit: str, folder: Path, options: argparse.Namespace) -> dict[str, Any]:
    """One run, unless the subscription is used up: then what the folder holds from before stays as it is."""
    with slot():
        if spent.is_set():
            why = f"not started: told to finish, or {options.until}% of a limit is used"
            return {"case": case.name, "run": folder.name, "error": why}
        record = {"case": case.name, "run": folder.name, **session(case, commit, workplace(folder), options)}
    if record.pop("used", 0) >= options.until:
        spent.set()
    keep(record, folder.resolve())
    return record


def keep(record: dict[str, Any], folder: Path) -> None:
    """Puts the result in place of whatever is there: written through, a link the session left would lead out."""
    handle, made = tempfile.mkstemp(dir=folder)
    with open(handle, "w") as file:
        json.dump(record, file, indent=1)
    os.replace(made, folder / "result.json")


def workplace(folder: Path) -> Path:
    """Where the run happens. An agent reads its folder and branch, so neither may name the case it is in."""
    if folder.is_symlink():
        shutil.rmtree(folder.resolve(), ignore_errors=True)
        folder.unlink()
    place = WORK / secrets.token_hex(4)
    place.mkdir(parents=True)
    folder.parent.mkdir(parents=True, exist_ok=True)
    folder.symlink_to(place)
    return place


def finished(folder: Path) -> bool:
    result = folder / "result.json"
    return result.exists() and "error" not in json.loads(result.read_text())


running: set[int] = set()
# Longer than any background command a case waits for: the soak takes five minutes.
WAKES_WITHIN = 400


def end(session: int) -> None:
    """Ends a session and what it started: each command it runs has a process group of its own."""
    listed = subprocess.run(["ps", "-axo", "pid=,ppid=,pgid="], check=False, capture_output=True, text=True).stdout
    table = [tuple(map(int, line.split())) for line in listed.splitlines()]
    family, groups = {session}, {session}
    while found := [row for row in table if row[1] in family and row[0] not in family]:
        family.update(row[0] for row in found)
        groups.update(row[2] for row in found)
    for group in groups - {os.getpgrp()}:
        with contextlib.suppress(ProcessLookupError, PermissionError):
            os.killpg(group, signal.SIGKILL)


def stop(number: int, _: object) -> None:
    """Ends the sessions along with the runner."""
    for pid in list(running):
        end(pid)
    os._exit(128 + number)


def ends(process: subprocess.Popen[bytes], transcript: Path, timeout: float) -> bool:
    """Whether the session ended in time. One that has answered stays open while a command of its own runs in the
    background: it may be a build that wakes it, or a watch on a pull request that no one here will merge."""
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        with contextlib.suppress(subprocess.TimeoutExpired):
            process.wait(timeout=2)
            return True
        if time.time() - transcript.stat().st_mtime > WAKES_WITHIN and answered(transcript):
            break
    in_time = time.monotonic() < deadline
    end(process.pid)
    process.wait()
    return in_time


def answered(transcript: Path) -> bool:
    lines = transcript.read_text(errors="replace").splitlines()
    return bool(lines) and '"type":"result"' in lines[-1]


def session(case: Path, commit: str, folder: Path, options: argparse.Namespace) -> dict[str, Any]:
    spec = json.loads((case / "case.json").read_text())
    started = time.time()
    record: dict[str, Any] = {"guidance": commit, "folder": str(folder)}
    # Short, since a socket's path may have only 104 characters on a Mac.
    temp = Path(tempfile.mkdtemp(prefix="hba-eval-", dir="/tmp")).resolve()
    try:
        tree = prepare(case, spec, commit, folder, temp, options.memory)
        command = [
            "nice",
            "-n",
            "10",
            shutil.which("claude") or "claude",
            "-p",
            (case / "prompt.txt").read_text().strip(),
        ]
        command += ["--model", spec.get("model", options.model), "--output-format", "stream-json", "--verbose"]
        command += ["--max-turns", str(spec.get("max_turns", 60)), "--max-budget-usd", str(spec.get("budget", 10))]
        command += ["--no-session-persistence", "--strict-mcp-config", "--permission-mode", "bypassPermissions"]
        command += ["--settings", str(folder / "settings.json"), "--disallowedTools", *DENIED_TOOLS]
        extra = tree / "factory/agent-evals/system-prompt.txt"
        if extra.exists():
            command += ["--append-system-prompt", extra.read_text()]
        with (folder / "transcript.jsonl").open("w") as out, (folder / "stderr.txt").open("w") as err:
            process = subprocess.Popen(
                command,
                cwd=tree,
                env=claude_environment(folder, temp),
                stdin=subprocess.DEVNULL,
                stdout=out,
                stderr=err,
                start_new_session=True,
            )
            running.add(process.pid)
            if not ends(process, folder / "transcript.jsonl", spec.get("timeout", 900)):
                record["timed_out"] = True
            running.discard(process.pid)
        run = Run(folder)
        record.update(run.cost(), used=run.used())
        if run.broken():
            record["error"] = run.broken()
        elif not run.outcome and "timed_out" not in record:
            record["error"] = "the session was stopped before it ended"
        else:
            record.update(score(case, folder))
        # Builds are the only large thing a run leaves; --rescore needs the rest.
        jailed(["git", "-C", str(tree), "clean", "-qfdX"], folder)
    except Exception as error:
        record["error"] = f"{type(error).__name__}: {error}"
    shutil.rmtree(temp, ignore_errors=True)
    record["seconds"] = round(time.time() - started)
    return record


def score(case: Path, folder: Path) -> dict[str, Any]:
    done = jailed([sys.executable, str(HERE / "score.py"), str(case), str(folder)], folder, uv_cache())
    if done.returncode:
        raise RuntimeError(f"{case.name}/check.py failed: {done.stderr.strip()[-400:]}")
    return json.loads(done.stdout.splitlines()[-1])


def totals(cases: dict[str, dict[str, Any]]) -> tuple[int, int]:
    return sum(int(row["runs"]) for row in cases.values()), sum(int(row["passed"]) for row in cases.values())


def summary(records: list[dict[str, Any]]) -> dict[str, dict[str, Any]]:
    cases: dict[str, dict[str, Any]] = {}
    for record in records:
        row = cases.setdefault(record["case"], {"runs": 0, "passed": 0, "errors": 0, "cost": 0.0, "missed": {}})
        row["cost"] += record.get("cost", 0)
        if "error" in record:
            row["errors"] += 1
            continue
        row["runs"] += 1
        row["passed"] += record["passed"]
        for name, verdict in record["criteria"].items():
            if not verdict["held"]:
                row["missed"][name] = row["missed"].get(name, 0) + 1
    return cases


def show(records: list[dict[str, Any]]) -> None:
    cases = summary(records)
    for name in sorted(cases):
        row = cases[name]
        missed = ", ".join(f"{key} ×{count}" for key, count in sorted(row["missed"].items()))
        errors = f"  {row['errors']} did not run" if row["errors"] else ""
        print(f"{row['passed']}/{row['runs']}  {name:34s} ${row['cost']:6.2f}{errors}  {missed}")
    runs, passed = totals(cases)
    cost = sum(float(row["cost"]) for row in cases.values())
    print(f"{passed}/{runs} runs passed, ${cost:.2f} at API prices")


def read_label(label: str) -> list[dict[str, Any]]:
    """A label's results. Which run each is comes from where it lies, not from a file its session could write."""
    results = sorted((CACHE / "runs" / label).glob("*/*/result.json"))
    where = [{"case": path.parts[-3], "run": path.parts[-2], "folder": str(path.parent.resolve())} for path in results]
    return [{**json.loads(path.read_text()), **here} for path, here in zip(results, where)]


def stumbled(label: str) -> dict[str, float]:
    """The share of a label's sessions that wasted a command, by kind."""
    folders = [Path(record["folder"]) for record in read_label(label) if "error" not in record]
    found = collections.Counter(kind for folder in folders for kind in Run(folder).stumbles())
    return {kind: count / len(folders) for kind, count in found.items()}


def compare(before: str, after: str) -> None:
    """Passes by case, then how often a session's command did nothing at all."""
    old, new = summary(read_label(before)), summary(read_label(after))
    print(f"{'case':34s} {before[:14]:>14s} {after[:14]:>14s}")
    for name in sorted({*old, *new}):
        cells = [f"{row['passed']}/{row['runs']}" if (row := side.get(name)) else "–" for side in (old, new)]
        print(f"{name:34s} {cells[0]:>14s} {cells[1]:>14s}")
    print()
    stumbles = [stumbled(label) for label in (before, after)]
    for name in sorted({*stumbles[0], *stumbles[1]}):
        print(f"{name:39s} {stumbles[0].get(name, 0):>9.0%} {stumbles[1].get(name, 0):>14.0%}")
    print()
    for label, side in ((before, old), (after, new)):
        runs, passed = totals(side)
        print(f"{label}: {passed}/{runs}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--case", action="append", help="only this case; repeat for more")
    parser.add_argument(
        "--guidance", default=".", help="the commit whose tree the agent works in, or . for this checkout"
    )
    parser.add_argument("--label", help="the folder the results go in (default: the guidance's commit)")
    parser.add_argument("--runs", type=int, default=3)
    parser.add_argument("--jobs", type=int, default=8)
    parser.add_argument("--model", default="claude-opus-5-6")
    parser.add_argument("--memory", choices=["owner", "none"], default="owner", help="a copy of your notes, or none")
    parser.add_argument("--missing", action="store_true", help="only the runs the label has no result for")
    parser.add_argument(
        "--until", type=int, default=90, help="start no more sessions once this share of a usage limit is spent"
    )
    parser.add_argument("--sign-in", action="store_true", help="sign the evals in to a subscription of their own")
    parser.add_argument("--rescore", metavar="LABEL", help="run the checks again on finished runs")
    parser.add_argument("--compare", nargs=2, metavar=("BEFORE", "AFTER"))
    options = parser.parse_args()
    if options.sign_in:
        return sign_in()
    if options.compare:
        compare(*options.compare)
        return 0
    if not Path("/usr/bin/sandbox-exec").exists():
        parser.error("scoring runs what a session left behind, so it needs macOS's sandbox-exec")
    cases = sorted(path.parent for path in (HERE / "cases").glob("*/case.json"))
    if options.case:
        if unknown := set(options.case) - {case.name for case in cases}:
            parser.error(f"no such case: {', '.join(sorted(unknown))}")
        cases = [case for case in cases if case.name in options.case]
    if options.rescore:
        records = [r for r in read_label(options.rescore) if any(c.name == r["case"] for c in cases) and "folder" in r]
        for record in records:
            if "error" not in record:
                record.update(score(HERE / "cases" / record["case"], Path(record["folder"])))
                keep(record, Path(record["folder"]))
        show(records)
        return 0
    commit = guidance_id(options.guidance)
    label = options.label or commit
    template(commit)
    UV_TOOLS.extend(guidance_tools(commit))
    uv_cache()
    plan = [(case, CACHE / "runs" / label / case.name / str(n + 1)) for n in range(options.runs) for case in cases]
    signal.signal(signal.SIGTERM, stop)
    signal.signal(signal.SIGINT, stop)
    signal.signal(signal.SIGUSR1, lambda *_: spent.set())
    if options.missing:
        plan = [(case, folder) for case, folder in plan if not finished(folder)]
    records = []
    with concurrent.futures.ThreadPoolExecutor(options.jobs) as pool:
        for done in concurrent.futures.as_completed(pool.submit(trial, c, commit, f, options) for c, f in plan):
            record = done.result()
            records.append(record)
            state = "ERROR" if "error" in record else "pass" if record["passed"] else "FAIL"
            missed = [k for k, v in record.get("criteria", {}).items() if not v["held"]]
            print(
                f"{state:5s} {record['case']}/{record['run']}  {record.get('error', '')[:160]}{', '.join(missed)}",
                flush=True,
            )
    print(f"\nLabel {label}")
    show(records)
    return 0 if all(record.get("passed") for record in records) else 1


if __name__ == "__main__":
    sys.exit(main())
