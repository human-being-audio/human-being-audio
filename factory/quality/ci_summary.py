"""Write a CI job's ccache hit rate and failed tests to its GitHub step summary.

    python3 factory/quality/ci_summary.py ccache                               # after the build
    python3 factory/quality/ci_summary.py junit 'products/<p>/build/*/junit.xml'  # after tests fail

Both always exit 0, so a job that broke before it compiled or tested still finishes its summary, saying so. The ccache
numbers are this job's alone: every job sets CCACHE_STATSLOG, and ccache logs each compilation there, so the counters
saved in the restored cache never mix in. The hit rate is also printed as a notice, which ci_health.py reads back, and
a job whose rate cannot be read says why in a warning.

`ccache` then evicts every entry this build did not use, when the job set HBA_CCACHE_SINCE (the Unix time it cleared
its ccache) before restoring it: ccache marks an entry used on each hit, so what main saves is one build's entries, not
every entry it ever restored.
"""
import argparse
import glob
import html
import math
import os
import re
import shutil
import subprocess
import sys
import time
import xml.etree.ElementTree as ET

NOTICE_TITLE = "ccache"
MAX_LISTED = 50
OUTPUT_LINES = 30


def find_ccache(env=os.environ):
    # windows-release.ps1 puts the ccache it pins on the PATH of its own process only, and the runner's PATH can hold
    # another: the pinned copy wrote the log, so it reads it.
    tools = env.get("HBA_TOOLS_DIR")
    copies = sorted(glob.glob(os.path.join(tools, "ccache-*", "ccache.exe"))) if tools else []
    return copies[-1] if copies else shutil.which("ccache")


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


def missed_files(log):
    """The sources the stats log records as cache misses, in build order, without the build tree's `../` prefix."""
    missed, source = [], None
    with open(log, encoding="utf-8", errors="replace") as lines:
        for line in lines:
            line = line.rstrip("\r\n")
            if line.startswith("# "):
                source = line[2:]
            elif line == "cache_miss" and source:
                missed.append(re.sub(r"^(?:\.\.?/)+", "", source.replace("\\", "/")))
                source = None
    return missed


def ccache_report(ccache, log, run=subprocess.run):
    """The summary's markdown and the line to print: a notice with the hit rate, or a warning saying why there is
    none."""
    def problem(reason):
        return f"### ccache\n\n{html.escape(reason)}\n", f"::warning title={NOTICE_TITLE}::{reason}"

    if not log or not os.path.isfile(log) or os.path.getsize(log) == 0:
        return problem("No compilation went through ccache in this job.")
    if not ccache:
        return problem("ccache is not on this runner, so its log cannot be read.")
    env = {**os.environ, "CCACHE_STATSLOG": log}
    printed = run([ccache, "--print-log-stats"], capture_output=True, text=True, env=env)
    if printed.returncode:
        return problem(f"{ccache} --print-log-stats failed: {printed.stderr.strip()}")
    hits, lookups = hits_and_lookups(parse_counters(printed.stdout))
    if not lookups:
        return problem(f"{ccache} logged no cacheable compilation in {log}.")
    detail = run([ccache, "--show-log-stats", "-v"], capture_output=True, text=True, env=env).stdout.rstrip()
    line = hit_line(hits, lookups)
    markdown = (f"### ccache\n\n{line}.\n\n<details><summary>ccache --show-log-stats -v</summary>\n\n"
                f"<pre>{html.escape(detail)}</pre>\n</details>\n")
    missed = missed_files(log)
    if missed:
        listed = missed[:MAX_LISTED] + ([f"and {len(missed) - MAX_LISTED} more"] if len(missed) > MAX_LISTED else [])
        markdown += (f"\n<details><summary>The {len(missed)} that missed</summary>\n\n"
                     f"<pre>{html.escape(chr(10).join(listed))}</pre>\n</details>\n")
    return markdown, f"::notice title={NOTICE_TITLE}::{line}"


def megabytes(directory):
    total = 0
    for parent, _, files in os.walk(directory):
        for name in files:
            try:
                total += os.path.getsize(os.path.join(parent, name))
            except OSError:
                pass
    return total / 1e6


def keep_this_build(ccache, since, directory, run=subprocess.run, now=time.time):
    """Evict every entry of the ccache in `directory` that no compilation since the Unix time `since` used or wrote.
    Returns the summary's markdown and a warning to print, or None."""
    if not ccache or not directory or not os.path.isdir(directory):
        return "", None
    if not since:
        reason = ("HBA_CCACHE_SINCE is not set, so the saved cache would keep every entry it restored: write the Unix "
                  "time to $GITHUB_ENV where the job clears its ccache, before restoring it")
        return f"\n{html.escape(reason)}.\n", f"::warning title={NOTICE_TITLE}::{reason}"
    before = megabytes(directory)
    # Every entry this build used was touched at or after `since`; the extra second covers its rounding.
    age = math.ceil(now() - float(since)) + 1
    evicted = run([ccache, "--evict-older-than", f"{age}s"], capture_output=True, text=True)
    if evicted.returncode:
        reason = f"{ccache} --evict-older-than {age}s failed: {evicted.stderr.strip()}"
        return f"\n{html.escape(reason)}\n", f"::warning title={NOTICE_TITLE}::{reason}"
    return f"\nKept this build's {megabytes(directory):.0f} MB of the cache's {before:.0f} MB.\n", None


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
            ccache = find_ccache()
            markdown, notice = ccache_report(ccache, os.environ.get("CCACHE_STATSLOG"))
            kept, warning = keep_this_build(ccache, os.environ.get("HBA_CCACHE_SINCE"), os.environ.get("CCACHE_DIR"))
            markdown += kept
            for line in (notice, warning or kept.strip()):
                if line:
                    print(line)
        else:
            markdown = junit_report(sorted({p for pattern in args.patterns for p in glob.glob(pattern)}))
        write_summary(markdown)
    except Exception as error:  # The summary is a courtesy: it must never be the reason a job fails.
        print(f"::warning::ci_summary.py {args.action}: {error}", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
