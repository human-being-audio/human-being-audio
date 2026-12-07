"""Write a CI job's ccache hit rate and failed tests to its GitHub step summary.

    python3 factory/quality/ci_summary.py ccache                               # after the build
    python3 factory/quality/ci_summary.py junit 'products/<p>/build/*/junit.xml'  # after tests fail

Both always exit 0, so a job that broke before it compiled or tested still finishes its summary, saying so. The ccache
numbers are this job's alone: every job sets CCACHE_STATSLOG, and ccache logs each compilation there, so the counters
saved in the restored cache never mix in. The hit rate is also printed as a notice, which ci_health.py reads back.
"""
import argparse
import glob
import html
import os
import shutil
import subprocess
import sys
import xml.etree.ElementTree as ET

NOTICE_TITLE = "ccache"
MAX_LISTED = 50
OUTPUT_LINES = 30


def find_ccache(env=os.environ):
    found = shutil.which("ccache")
    if found or not env.get("HBA_TOOLS_DIR"):
        return found
    # windows-release.ps1 puts its ccache on the PATH of its own process only.
    copies = sorted(glob.glob(os.path.join(env["HBA_TOOLS_DIR"], "ccache-*", "ccache.exe")))
    return copies[-1] if copies else None


def parse_counters(text):
    """`ccache --print-log-stats` output: one `<counter id>\\t<value>` per line."""
    counters = {}
    for line in text.splitlines():
        name, _, value = line.partition("\t")
        if value.strip().isdigit():
            counters[name.strip()] = int(value)
    return counters


def hits_and_lookups(counters):
    hits = counters.get("direct_cache_hit", 0) + counters.get("preprocessed_cache_hit", 0)
    return hits, hits + counters.get("cache_miss", 0)


def hit_line(hits, lookups):
    return f"{hits} of {lookups} compilations came from the cache ({100 * hits / lookups:.1f} %)"


def ccache_report(ccache, log, run=subprocess.run):
    """The summary's markdown and the notice to print, or None when nothing was logged."""
    if not log or not os.path.isfile(log) or os.path.getsize(log) == 0:
        return "### ccache\n\nNo compilation went through ccache in this job.\n", None
    if not ccache:
        return "### ccache\n\nccache is not on this runner, so its log cannot be read.\n", None
    env = {**os.environ, "CCACHE_STATSLOG": log}
    printed = run([ccache, "--print-log-stats"], capture_output=True, text=True, env=env)
    if printed.returncode:
        return f"### ccache\n\n`ccache --print-log-stats` failed: {html.escape(printed.stderr.strip())}\n", None
    hits, lookups = hits_and_lookups(parse_counters(printed.stdout))
    if not lookups:
        return "### ccache\n\nNo cacheable compilation in this job.\n", None
    detail = run([ccache, "--show-log-stats", "-v"], capture_output=True, text=True, env=env).stdout.rstrip()
    line = hit_line(hits, lookups)
    markdown = (f"### ccache\n\n{line}.\n\n<details><summary>ccache --show-log-stats -v</summary>\n\n"
                f"<pre>{html.escape(detail)}</pre>\n</details>\n")
    return markdown, f"::notice title={NOTICE_TITLE}::{line}"


def junit_report(paths):
    """Markdown naming every failed test in CTest's JUnit files."""
    if not paths:
        return "### Failed tests\n\nNo JUnit results: the tests did not run.\n"
    total, failed = 0, []
    for path in paths:
        try:
            suite = ET.parse(path).getroot()
        except (ET.ParseError, OSError) as error:
            failed.append((path, f"unreadable JUnit file: {error}", ""))
            continue
        for case in suite.iter("testcase"):
            total += 1
            problem = case.find("failure")
            if problem is None:
                problem = case.find("error")
            if problem is not None or case.get("status") == "fail":
                message = problem.get("message", "") if problem is not None else "Failed"
                output = (case.findtext("system-out") or "").rstrip().splitlines()[-OUTPUT_LINES:]
                failed.append((case.get("name", "?"), message, "\n".join(output)))
    if not failed:
        return f"### Failed tests\n\nNone of {total} tests failed: the job failed elsewhere.\n"
    lines = [f"### Failed tests\n\n{len(failed)} of {total} tests failed.\n"]
    for name, message, output in failed[:MAX_LISTED]:
        lines.append(f"- **{html.escape(name)}**: {html.escape(message)}")
        if output:
            lines.append(f"  <details><summary>Last lines of its output</summary><pre>{html.escape(output)}</pre>"
                         "</details>")
    if len(failed) > MAX_LISTED:
        lines.append(f"- and {len(failed) - MAX_LISTED} more: see the uploaded JUnit file.")
    return "\n".join(lines) + "\n"


def write_summary(markdown, env=os.environ):
    path = env.get("GITHUB_STEP_SUMMARY")
    if path:
        with open(path, "a", encoding="utf-8") as summary:
            summary.write(markdown + "\n")
    else:
        print(markdown)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    actions = parser.add_subparsers(dest="action", required=True)
    actions.add_parser("ccache")
    junit = actions.add_parser("junit")
    junit.add_argument("patterns", nargs="+", help="JUnit files or glob patterns")
    args = parser.parse_args(argv)
    try:
        if args.action == "ccache":
            markdown, notice = ccache_report(find_ccache(), os.environ.get("CCACHE_STATSLOG"))
            if notice:
                print(notice)
        else:
            markdown = junit_report(sorted({p for pattern in args.patterns for p in glob.glob(pattern)}))
        write_summary(markdown)
    except Exception as error:  # The summary is a courtesy: it must never be the reason a job fails.
        print(f"::warning::ci_summary.py {args.action}: {error}", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
