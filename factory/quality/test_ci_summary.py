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

    def test_a_job_that_compiled_nothing_says_so_without_a_notice(self):
        for log in (None, str(self.log.with_name("missing.log"))):
            with self.subTest(log=log):
                markdown, notice = ci_summary.ccache_report("ccache", log)
                self.assertIsNone(notice)
                self.assertIn("No compilation went through ccache", markdown)
        markdown, notice = ci_summary.ccache_report(None, str(self.log))
        self.assertIsNone(notice)
        self.assertIn("ccache is not on this runner", markdown)

    def test_a_ccache_that_cannot_read_its_log_is_reported_not_counted_as_zero(self):
        run, _ = fake_ccache({"--print-log-stats": ""}, returncode=1)
        markdown, notice = ci_summary.ccache_report("ccache", str(self.log), run)
        self.assertIsNone(notice)
        self.assertIn("failed: no such option", markdown)

    def test_windows_finds_the_ccache_its_build_script_unpacked(self):
        tools = Path(self.tmp.name) / "tools"
        (tools / "ccache-4.14.3-windows-x86_64").mkdir(parents=True)
        (tools / "ccache-4.14.3-windows-x86_64" / "ccache.exe").write_text("")
        with unittest.mock.patch("shutil.which", return_value=None):
            self.assertEqual(ci_summary.find_ccache({"HBA_TOOLS_DIR": str(tools)}),
                             str(tools / "ccache-4.14.3-windows-x86_64" / "ccache.exe"))
            self.assertIsNone(ci_summary.find_ccache({}))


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
