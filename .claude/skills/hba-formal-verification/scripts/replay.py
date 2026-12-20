"""Run one isolated factory unittest against two reviewed Git blobs and the working copy."""

import argparse
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path


class ReplayResult(unittest.TestResult):
    assertion = None

    def addFailure(self, test, err):
        if isinstance(err[1], AssertionError):
            self.assertion = str(err[1])
        super().addFailure(test, err)


def run_case(source, test, expected):
    sys.path.insert(0, str(Path.cwd()))
    suite = unittest.defaultTestLoader.loadTestsFromName(test)
    result = ReplayResult()
    suite.run(result)
    for case, detail in result.errors + result.failures:
        print(case, detail, sep="\n")
    module = sys.modules.get(Path(source).stem)
    if module is None or getattr(module, "__file__", None) != str(Path.cwd() / source):
        raise SystemExit(f"The test must import the selected {source}")
    if result.testsRun != 1 or result.skipped or result.expectedFailures or result.unexpectedSuccesses or result.errors:
        raise SystemExit("Expected one test without errors, skips or expected failures")
    if expected:
        if len(result.failures) != 1 or not result.assertion or expected not in result.assertion:
            raise SystemExit("Missing historical assertion. Check the trace and selected revision.")
        print("Confirmed historical failure")
    elif not result.wasSuccessful():
        raise SystemExit("Expected a passing test")
    else:
        print(f"PASS {test}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="Repo-relative factory Python file to vary")
    parser.add_argument("test", help="Sibling test_module.Class.method")
    parser.add_argument("before", help="Reviewed commit before the fix")
    parser.add_argument("after", help="Reviewed commit with the fix")
    parser.add_argument("--fixture", action="append", default=[], help="Additional sibling module name")
    parser.add_argument("--failure", required=True, help="Expected text in the failing assertion")
    args = parser.parse_args()
    source = args.source
    names = args.test.split(".")
    if (
        source.parent not in (Path("factory/quality"), Path("factory/release"))
        or source.suffix != ".py"
        or not source.is_file()
        or len(names) != 3
        or not all(name.isidentifier() for name in [*names, *args.fixture])
        or not args.failure.strip()
    ):
        parser.error("Run from HBA root with a factory module, test_module.Class.method and a specific failure")

    env = {**os.environ, "PYTHONPATH": "", "PYTHONDONTWRITEBYTECODE": "1"}
    for stage, ref in (("before", args.before), ("after", args.after), ("working", None)):
        with tempfile.TemporaryDirectory() as scratch:
            dest = Path(scratch) / source
            dest.parent.mkdir(parents=True)
            for module in [names[0], *args.fixture]:
                shutil.copyfile(source.with_name(f"{module}.py"), dest.with_name(f"{module}.py"))
            if ref is None:
                shutil.copyfile(source, dest)
            else:
                ref = subprocess.check_output(
                    ["git", "rev-parse", "--verify", "--end-of-options", f"{ref}^{{commit}}"], text=True
                ).strip()
                dest.write_bytes(subprocess.check_output(["git", "show", f"{ref}:{source}"]))
            print(stage, ref or source, flush=True)
            expected = args.failure if stage == "before" else ""
            result = subprocess.run(
                [sys.executable, str(Path(__file__).resolve()), "--run-case", source.name, args.test, expected],
                cwd=dest.parent,
                env=env,
                timeout=30,
                check=False,
            )
            if result.returncode:
                raise SystemExit(f"Replay failed on {stage}")


if __name__ == "__main__":
    if sys.argv[1:2] == ["--run-case"]:
        run_case(*sys.argv[2:])
    else:
        main()
