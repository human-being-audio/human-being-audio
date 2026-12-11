import os
import subprocess
import tempfile
import unittest
import unittest.mock
from pathlib import Path

import ci_summary

PRINTED = "cache_miss\t2\ndirect_cache_hit\t5\npreprocessed_cache_hit\t1\nlocal_storage_hit\t6\nstats_zeroed_timestamp\t0\n"

JUNIT = """<?xml version="1.0" encoding="UTF-8"?>
<testsuite name="(empty)" tests="3" failures="1" disabled="0" skipped="0" hostname="" time="2">
  <testcase name="engine renders" classname="engine renders" time="0.1" status="run"><system-out>ok</system-out></testcase>
  <testcase name="Tail &lt;covers&gt; the decay" classname="t" time="0.2" status="fail">
    <failure message="Failed"/>
    <system-out>line 1
REQUIRE( tail &gt;= 2.0 ) failed</system-out>
  </testcase>
  <testcase name="ui.script.timeout" classname="u" time="60" status="fail"><failure message="Timeout"/></testcase>
</testsuite>
"""


def fake_ccache(outputs, returncode=0):
    calls = []

    def run(command, **kwargs):
        calls.append((command, kwargs["env"]["CCACHE_STATSLOG"]))
        return subprocess.CompletedProcess(command, returncode, outputs[command[1]], "no such option")
    return run, calls


class CcacheTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.log = Path(self.tmp.name) / "stats.log"
        self.log.write_text("# 2026-12-06\ndirect_cache_hit\n")

    def tearDown(self):
        self.tmp.cleanup()

    def test_counts_this_jobs_logged_compilations(self):
        run, calls = fake_ccache({"--print-log-stats": PRINTED, "--show-log-stats": "Hits: 6 / 8 <75%>\n"})
        markdown, notice = ci_summary.ccache_report("ccache", str(self.log), run)
        self.assertEqual(notice, "::notice title=ccache::6 of 8 compilations came from the cache (75.0 %)")
        self.assertIn("6 of 8 compilations came from the cache (75.0 %).", markdown)
        self.assertIn("Hits: 6 / 8 &lt;75%&gt;", markdown)
        self.assertEqual({log for _, log in calls}, {str(self.log)})

    def test_a_job_whose_rate_cannot_be_read_says_why_in_a_warning(self):
        for log in (None, str(self.log.with_name("missing.log"))):
            with self.subTest(log=log):
                markdown, line = ci_summary.ccache_report("ccache", log)
                self.assertEqual(line, "::warning title=ccache::No compilation went through ccache in this job.")
                self.assertIn("No compilation went through ccache", markdown)
        markdown, line = ci_summary.ccache_report(None, str(self.log))
        self.assertTrue(line.startswith("::warning title=ccache::ccache is not on this runner"), line)
        self.assertIn("ccache is not on this runner", markdown)

    def test_a_ccache_that_cannot_read_its_log_is_reported_not_counted_as_zero(self):
        run, _ = fake_ccache({"--print-log-stats": ""}, returncode=1)
        markdown, line = ci_summary.ccache_report("ccache", str(self.log), run)
        self.assertEqual(line, "::warning title=ccache::ccache --print-log-stats failed: no such option")
        self.assertIn("failed: no such option", markdown)

    def test_lists_the_sources_that_missed_from_the_build_tree(self):
        self.log.write_text("# ../../src/a.cpp\ndirect_cache_hit\n# ../../../.cpm-cache/juce/b.cpp\ncache_miss\n"
                            "local_storage_miss\n# _deps\\visage-build\\c.cpp\r\ncache_miss\r\n# d.cpp\nuncacheable\n")
        self.assertEqual(ci_summary.missed_files(str(self.log)), [".cpm-cache/juce/b.cpp", "_deps/visage-build/c.cpp"])
        run, _ = fake_ccache({"--print-log-stats": PRINTED, "--show-log-stats": ""})
        markdown, _ = ci_summary.ccache_report("ccache", str(self.log), run)
        self.assertIn("The 2 that missed", markdown)
        self.assertIn(".cpm-cache/juce/b.cpp\n_deps/visage-build/c.cpp", markdown)

    def test_windows_reads_the_log_with_the_ccache_its_build_script_pinned(self):
        tools = Path(self.tmp.name) / "tools"
        (tools / "ccache-4.14.3-windows-x86_64").mkdir(parents=True)
        (tools / "ccache-4.14.3-windows-x86_64" / "ccache.exe").write_text("")
        with unittest.mock.patch("shutil.which", return_value="/usr/bin/ccache"):
            self.assertEqual(ci_summary.find_ccache({"HBA_TOOLS_DIR": str(tools)}),
                             str(tools / "ccache-4.14.3-windows-x86_64" / "ccache.exe"))
            self.assertEqual(ci_summary.find_ccache({"HBA_TOOLS_DIR": str(Path(self.tmp.name) / "none")}),
                             "/usr/bin/ccache")
            self.assertEqual(ci_summary.find_ccache({}), "/usr/bin/ccache")


class KeepThisBuildTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.cache = Path(self.tmp.name) / ".ccache"
        (self.cache / "a").mkdir(parents=True)
        (self.cache / "a" / "entry").write_bytes(b"x" * 3_000_000)

    def tearDown(self):
        self.tmp.cleanup()

    def test_evicts_every_entry_older_than_the_build(self):
        calls = []

        def run(command, **kwargs):
            calls.append(command)
            (self.cache / "a" / "entry").write_bytes(b"x" * 1_000_000)
            return subprocess.CompletedProcess(command, 0, "", "")
        markdown, warning = ci_summary.keep_this_build("ccache", "1000", str(self.cache), run, now=lambda: 1599.2)
        # Everything touched since 1000 is younger than 601 s.
        self.assertEqual(calls, [["ccache", "--evict-older-than", "601s"]])
        self.assertIsNone(warning)
        self.assertIn("Kept this build's 1 MB of the cache's 3 MB.", markdown)

    def test_a_job_that_does_not_say_when_its_build_started_is_warned_and_keeps_its_cache(self):
        run = unittest.mock.Mock()
        markdown, warning = ci_summary.keep_this_build("ccache", None, str(self.cache), run)
        run.assert_not_called()
        self.assertTrue(warning.startswith("::warning title=ccache::HBA_CCACHE_SINCE is not set"), warning)
        self.assertIn("$GITHUB_ENV", markdown)

    def test_no_cache_or_no_ccache_is_left_alone_and_a_failed_eviction_is_warned(self):
        run = unittest.mock.Mock()
        self.assertEqual(ci_summary.keep_this_build("ccache", "1", str(self.cache / "missing"), run), ("", None))
        self.assertEqual(ci_summary.keep_this_build(None, "1", str(self.cache), run), ("", None))
        run.assert_not_called()
        failed = lambda command, **_: subprocess.CompletedProcess(command, 1, "", "unknown option")
        _, warning = ci_summary.keep_this_build("ccache", "1", str(self.cache), failed, now=lambda: 10)
        self.assertEqual(warning, "::warning title=ccache::ccache --evict-older-than 10s failed: unknown option")


class JunitTests(unittest.TestCase):
    def test_names_each_failed_test_with_its_reason_and_last_output(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "junit.xml"
            path.write_text(JUNIT)
            markdown = ci_summary.junit_report([str(path)])
        self.assertIn("2 of 3 tests failed.", markdown)
        self.assertIn("- **Tail &lt;covers&gt; the decay**: Failed", markdown)
        self.assertIn("REQUIRE( tail &gt;= 2.0 ) failed", markdown)
        self.assertIn("- **ui.script.timeout**: Timeout", markdown)
        self.assertNotIn("engine renders", markdown)

    def test_missing_or_passing_results_say_what_happened(self):
        self.assertIn("the tests did not run", ci_summary.junit_report([]))
        with tempfile.TemporaryDirectory() as tmp:
            passing = Path(tmp) / "junit.xml"
            passing.write_text(JUNIT.replace('status="fail"', 'status="run"').replace("<failure", "<properties"))
            self.assertIn("None of 3 tests failed", ci_summary.junit_report([str(passing)]))
            broken = Path(tmp) / "broken.xml"
            broken.write_text("<testsuite>")
            self.assertIn("unreadable JUnit file", ci_summary.junit_report([str(broken)]))

    def test_the_command_writes_the_step_summary_and_never_fails(self):
        with tempfile.TemporaryDirectory() as tmp:
            summary = Path(tmp) / "summary.md"
            with unittest.mock.patch.dict(os.environ, {"GITHUB_STEP_SUMMARY": str(summary)}):
                self.assertEqual(ci_summary.main(["junit", str(Path(tmp) / "*" / "junit.xml")]), 0)
                with unittest.mock.patch("ci_summary.junit_report", side_effect=RuntimeError("boom")), \
                        unittest.mock.patch("sys.stderr") as stderr:
                    self.assertEqual(ci_summary.main(["junit", "x.xml"]), 0)
                self.assertIn("boom", "".join(str(c) for c in stderr.mock_calls))
            self.assertIn("the tests did not run", summary.read_text())


if __name__ == "__main__":
    unittest.main()
