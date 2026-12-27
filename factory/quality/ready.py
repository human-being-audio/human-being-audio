"""Get this branch ready to commit: python3 factory/quality/ready.py

Formats the lines changed since main with the versions CI uses, then runs its quick checks side by side: Ruff, ty,
the repo's rules and, where the change can reach them, the release tests. Uncommitted and new files count as changed.
Exits 1 if a check fails, and ends with the slower suites CI will run for this change."""

from __future__ import annotations

import argparse
import concurrent.futures
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from collections.abc import Mapping, Sequence
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import native

ROOT = Path(__file__).resolve().parents[2]
WORKFLOW = ".github/workflows/native.yml"
# The website's tests that compare its guides with the C++ they quote. They need no `npm ci`.
CPP = re.compile(r"^(?:products|modules)/.*\.(?:h|cpp)$")
QUOTES = ("web/tests/learn.test.ts", "web/tests/guide-excerpts.test.ts")
# What factory/release's tests read, beside factory itself.
RELEASE_INPUTS = re.compile(
    r"^(factory/|\.github/|cmake/|studio\.json$|web/lib/|products/[^/]+/(CMakeLists\.txt$|docs/|presets/|README\.md$))"
)


def git(*args: str, environment: Mapping[str, str] | None = None) -> str:
    return subprocess.run(
        ["git", *args], cwd=ROOT, env=environment, check=True, stdout=subprocess.PIPE, text=True
    ).stdout.strip()


def changed_since(base: str) -> list[str]:
    """Every file that differs from `base`, whether it is committed, edited, new or gone."""
    edited = git("diff", "--name-only", "--no-renames", "-z", base)
    new = git("ls-files", "--others", "--exclude-standard", "-z")
    return sorted({path for path in (edited + "\0" + new).split("\0") if path})


def formatted_trees(workflow: str) -> list[str]:
    """The path arguments CI gives git-clang-format."""
    found = re.search(r"git-clang-format.*? -- (.*?) \\\n\s*(.*?)(?: \|\||\n)", workflow)
    if not found:
        raise SystemExit(f"{WORKFLOW} no longer has a git-clang-format line this script can read.")
    return [part.strip("'\"") for part in f"{found[1]} {found[2]}".split()]


def python_tools(workflow: str) -> dict[str, str]:
    return {name.partition("==")[0]: name for name in re.findall(r"uvx ((?:ruff|ty)==[0-9.]+)", workflow)}


def format_cpp(base: str, trees: Sequence[str]) -> str:
    tool = Path(shutil.which("clang-format-22") or ROOT / ".claude/bin/clang-format")
    script = shutil.which("git-clang-format-22") or str(ROOT / ".claude/bin/git-clang-format")
    with tempfile.TemporaryDirectory() as folder:
        index = Path(folder, "index")
        shutil.copy(Path(git("rev-parse", "--path-format=absolute", "--git-path", "index")), index)
        environment = {**os.environ, "GIT_INDEX_FILE": str(index)}
        git("add", "--intent-to-add", "--all", environment=environment)
        done = subprocess.run(
            [script, "--force", "--binary", str(tool), base, "--", *trees],
            cwd=ROOT,
            env=environment,
            check=False,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
        )
    # 1 is what it returns when it has changed something, and also when it has failed.
    if done.returncode and "changed files:" not in done.stdout:
        raise SystemExit(done.stdout)
    return done.stdout


def slower_suites(changes: Sequence[str]) -> list[str]:
    plan = native.plan_checks(list(native.catalog.products()), changes, event="pull_request", base=None)
    suites = []
    if plan["products"]:
        suites.append(f"the build and tests of {', '.join(plan['products'])}")
    if "modules" in plan["jobs"]:
        suites.append("the shared modules' tests")
    if "website" in plan["jobs"]:
        suites.append("the website's tests: cd web && npm ci && npm test")
    if any(path.startswith("film/") for path in changes):
        suites.append("ty and the unit tests of film/")
    return suites


def main() -> int:
    base = git("merge-base", "origin/main", "HEAD")
    changes = changed_since(base)
    if not changes:
        print("Nothing has changed since main.")
        return 0
    workflow = (ROOT / WORKFLOW).read_text(encoding="utf-8")
    print(format_cpp(base, formatted_trees(workflow)).strip())
    python = [path for path in changes if path.endswith((".py", ".pyi"))]
    left = [path for path in python if (ROOT / path).is_file()]
    tools = python_tools(workflow)
    checks: dict[str, list[str]] = {}
    if left:
        subprocess.run(["uvx", tools["ruff"], "format", *left], cwd=ROOT, check=True)
    if python:
        checks["ruff"] = ["uvx", tools["ruff"], "check"]
        checks["ty"] = ["uvx", tools["ty"], "check"]
    suites = ["factory/quality", *(["factory/release"] if any(map(RELEASE_INPUTS.match, changes)) else [])]
    checks.update({suite: [sys.executable, "factory/quality/run_tests.py", suite] for suite in suites})
    if any(CPP.match(path) for path in changes) and shutil.which("node"):
        checks["the website's guides quote the code as it is"] = ["node", "--test", *QUOTES]

    def run(command: Sequence[str]) -> tuple[int, str, float]:
        start = time.monotonic()
        done = subprocess.run(
            command, cwd=ROOT, check=False, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True
        )
        return done.returncode, done.stdout, time.monotonic() - start

    failed = []
    with concurrent.futures.ThreadPoolExecutor(len(checks)) as pool:
        for name, (status, said, took) in zip(checks, pool.map(run, checks.values())):
            print(f"{'FAILED' if status else 'ok':<7}{name} ({took:.0f} s)")
            if status:
                failed.append(name)
                print(said)
    slower = slower_suites(changes)
    if slower:
        print("\nCI will also run (AGENTS.md has the commands):\n" + "\n".join(f"- {suite}" for suite in slower))
    print(f"\n{'NOT READY: ' + ', '.join(failed) if failed else 'READY'}")
    return int(bool(failed))


if __name__ == "__main__":
    argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter).parse_args()
    raise SystemExit(main())
