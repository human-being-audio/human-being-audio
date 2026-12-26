import json
import os
import subprocess
import tempfile
import unittest
import unittest.mock
from pathlib import Path

import ci_summary

PRINTED = (
    "cache_miss\t2\ndirect_cache_hit\t5\npreprocessed_cache_hit\t1\nlocal_storage_hit\t6\nstats_zeroed_timestamp\t0\n"
)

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
        self.log.write_text(
            "# ../../src/a.cpp\ndirect_cache_hit\n# ../../../.cpm-cache/juce/b.cpp\ncache_miss\n"
            "local_storage_miss\n# _deps\\visage-build\\c.cpp\r\ncache_miss\r\n# d.cpp\nuncacheable\n"
        )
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
            self.assertEqual(
                ci_summary.find_ccache({"HBA_TOOLS_DIR": str(tools)}),
                str(tools / "ccache-4.14.3-windows-x86_64" / "ccache.exe"),
            )
            self.assertEqual(
                ci_summary.find_ccache({"HBA_TOOLS_DIR": str(Path(self.tmp.name) / "none")}), "/usr/bin/ccache"
            )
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
        assert warning is not None
        self.assertTrue(warning.startswith("::warning title=ccache::HBA_CCACHE_SINCE is not set"), warning)
        self.assertIn("$GITHUB_ENV", markdown)

    def test_no_cache_or_no_ccache_is_left_alone_and_a_failed_eviction_is_warned(self):
        run = unittest.mock.Mock()
        self.assertEqual(ci_summary.keep_this_build("ccache", "1", str(self.cache / "missing"), run), ("", None))
        self.assertEqual(ci_summary.keep_this_build(None, "1", str(self.cache), run), ("", None))
        run.assert_not_called()

        def failed(command, **_):
            return subprocess.CompletedProcess(command, 1, "", "unknown option")

        _, warning = ci_summary.keep_this_build("ccache", "1", str(self.cache), failed, now=lambda: 10)
        self.assertEqual(warning, "::warning title=ccache::ccache --evict-older-than 10s failed: unknown option")

    def test_skips_eviction_off_main_while_still_requiring_since(self):
        run = unittest.mock.Mock()
        self.assertEqual(
            ci_summary.keep_this_build("ccache", "1000", str(self.cache), run, ref="refs/pull/42/merge"),
            ("", None),
        )
        self.assertEqual(
            ci_summary.keep_this_build(
                "ccache", "1000", str(self.cache), run, ref="refs/heads/gh-readonly-queue/main/pr-42"
            ),
            ("", None),
        )
        run.assert_not_called()
        _, warning = ci_summary.keep_this_build("ccache", None, str(self.cache), run, ref="refs/pull/42/merge")
        assert warning is not None
        self.assertTrue(warning.startswith("::warning title=ccache::HBA_CCACHE_SINCE is not set"), warning)

        def ok(command, **_):
            return subprocess.CompletedProcess(command, 0, "", "")

        markdown, warning = ci_summary.keep_this_build(
            "ccache", "1000", str(self.cache), ok, now=lambda: 1100.0, ref="refs/heads/main"
        )
        self.assertIsNone(warning)
        self.assertIn("Kept this build's", markdown)


def budget_files(tmp, budget=60, allowance=()):
    presets, allowed = Path(tmp) / "presets.json", Path(tmp) / "allowance.json"
    presets.write_text(json.dumps({"testPresets": [{"name": "tests", "execution": {"timeout": budget}}]}))
    allowed.write_text(
        json.dumps({"allowance": [{"product": p, "test": t, "seconds": s, "reason": "r"} for p, t, s in allowance]})
    )
    return presets, allowed


class JunitTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.junit = Path(self.tmp.name) / "products" / "kick-stencil" / "build" / "ci" / "junit.xml"
        self.junit.parent.mkdir(parents=True)
        self.junit.write_text(JUNIT)

    def tearDown(self):
        self.tmp.cleanup()

    def report(self, outcome=None, allowance=()):
        return ci_summary.junit_report([str(self.junit)], outcome, *budget_files(self.tmp.name, 60, allowance))

    def test_names_each_failed_test_with_its_reason_and_last_output(self):
        markdown, _ = self.report()
        self.assertIn("2 of 3 tests failed.", markdown)
        self.assertIn("- **Tail &lt;covers&gt; the decay**: Failed", markdown)
        self.assertIn("REQUIRE( tail &gt;= 2.0 ) failed", markdown)
        self.assertIn("- **ui.script.timeout**: Timeout", markdown)
        self.assertNotIn("- **engine renders**", markdown)

    def test_a_passing_suite_reports_its_count_times_and_slowest_tests_as_a_notice(self):
        self.junit.write_text(JUNIT.replace('status="fail"', 'status="run"').replace("<failure", "<properties"))
        markdown, lines = self.report(allowance=[("kick-stencil", "ui.script.timeout", 120)])
        self.assertIn("### Tests: kick-stencil\n\n3 tests ran for 60.3 s between them, in 2 s.", markdown)
        self.assertIn(
            "| 60.0 | 120 | ui.script.timeout |\n| 0.2 | 60 | Tail &lt;covers&gt; the decay |\n"
            "| 0.1 | 60 | engine renders |",
            markdown,
        )
        self.assertNotIn("Failed tests", markdown)
        self.assertEqual(
            lines, ["::notice title=tests::kick-stencil: tests=3 cpu=60.3 real=2 slowest=60.0 ui.script.timeout"]
        )
        title, _message = lines[0].removeprefix("::notice title=").split("::", 1)
        self.assertEqual(title, ci_summary.TESTS_TITLE)
        # An allowed test that is not the suite's slowest is still printed as an allowance line in the same notice.
        _, multi = self.report(
            allowance=[("kick-stencil", "ui.script.timeout", 120), ("kick-stencil", "engine renders", 90)]
        )
        self.assertEqual(
            multi,
            [
                (
                    "::notice title=tests::kick-stencil: tests=3 cpu=60.3 real=2 slowest=60.0 ui.script.timeout"
                    "%0Akick-stencil: allowance=0.1 engine renders"
                )
            ],
        )

    def test_a_test_that_passed_on_a_second_try_is_a_warning(self):
        said = (
            "Recovered: Kick Stencil painted its editor on launch 2 of 2. Launch 1 did not paint its editor in 15.0 s. "
            "Threads: Kick Stencil in futex_wait_queue"
        )
        self.junit.write_text(JUNIT.replace("<system-out>ok</system-out>", f"<system-out>launch\n{said}</system-out>"))
        markdown, lines = self.report()
        self.assertIn(f"::warning title=recovered test::kick-stencil: engine renders: {said}", lines)
        self.assertIn(
            "### Recovered tests\n\nThese passed on a second try:\n\n- **engine renders**: Kick Stencil painted its "
            "editor on launch 2 of 2.",
            markdown,
        )
        # A failed test's output is the failure's, not a recovery.
        self.junit.write_text(JUNIT.replace("line 1", said))
        markdown, lines = self.report()
        self.assertNotIn("Recovered tests", markdown)
        self.assertFalse([line for line in lines if line.startswith("::warning")])

    def test_the_recovery_marker_is_the_one_the_editor_check_prints(self):
        script = (ci_summary.ROOT / "factory/release/standalone-linux.py").read_text()
        self.assertIn(f'RECOVERED = "{ci_summary.RECOVERED}"', script)

    def test_a_test_stopped_at_its_time_is_an_error_that_says_what_to_do(self):
        _, lines = self.report()
        self.assertEqual(
            lines[0],
            "::error title=test budget::kick-stencil: “ui.script.timeout” ran past the 60 s every test has "
            "(cmake/native-presets.json) and was stopped after 60 s. Make it cheaper (sample its sweep with "
            "hba/core/test/sweep.h, render less), split it into tests that each fit, or add it to "
            "cmake/test-budget/allowance.json with the reason it needs longer.",
        )
        _, allowed = self.report(allowance=[("kick-stencil", "ui.script.timeout", 120)])
        self.assertIn("ran past its allowance of 120 s in cmake/test-budget/allowance.json", allowed[0])
        self.assertIn("or raise its allowance with the reason it needs longer.", allowed[0])
        self.assertTrue(lines[1].startswith("::notice title=tests::kick-stencil: tests=3"), lines)

    def passing(self, times, output="ok", folder="ci"):
        junit = self.junit.parent.parent / folder / "junit.xml"
        junit.parent.mkdir(exist_ok=True)
        cases = "".join(
            f'<testcase name="{name}" time="{took}" status="run"><system-out>{output}</system-out></testcase>'
            for name, took in times.items()
        )
        junit.write_text(f'<testsuite time="1">{cases}</testsuite>')
        return junit

    def warnings(self, *paths, allowance=()):
        files = budget_files(self.tmp.name, 60, allowance)
        markdown, lines = ci_summary.junit_report([str(p) for p in paths], None, *files)
        return markdown, [line for line in lines if line.startswith("::warning")]

    def test_a_passing_test_near_its_time_is_a_warning_that_says_what_to_do(self):
        markdown, warnings = self.warnings(self.passing({"slow sweep": 45.1, "at three quarters": 45, "quick": 1}))
        said = (
            "kick-stencil: “slow sweep” passed in 45.1 s, near the 60 s every test has (cmake/native-presets.json): a "
            "slower runner would stop it. Make it cheaper (sample its sweep with hba/core/test/sweep.h, render less), "
            "split it into tests that each fit, or add it to cmake/test-budget/allowance.json with the reason it needs "
            "longer."
        )
        self.assertEqual(warnings, [f"::warning title=test budget::{said}"])
        self.assertIn(f"### Tests near their time\n\n- {said}\n", markdown)
        # An allowance is the test's own limit, whether it leaves room or not.
        slow = self.passing({"slow sweep": 80})
        self.assertEqual(self.warnings(slow, allowance=[("kick-stencil", "slow sweep", 120)])[1], [])
        _, (allowed,) = self.warnings(slow, allowance=[("kick-stencil", "slow sweep", 90)])
        self.assertIn("passed in 80.0 s, near its allowance of 90 s in cmake/test-budget/allowance.json", allowed)
        self.assertIn("or raise its allowance with the reason it needs longer.", allowed)

    def test_no_warning_for_a_test_with_time_left_or_that_failed_or_ran_twice(self):
        markdown, warnings = self.warnings(self.passing({"steady": 44, "quick": 1}))
        self.assertEqual(warnings, [])
        self.assertNotIn("near their time", markdown)
        self.assertEqual(self.warnings(self.passing({"launch": 50}, "Recovered: on launch 2 of 2"))[1][1:], [])
        self.junit.write_text(JUNIT.replace('time="0.2"', 'time="50"'))
        self.assertEqual(self.warnings(self.junit)[1], [], "the failure is what to read")

    def test_the_warnings_near_the_time_are_few_and_one_a_test(self):
        slow = self.passing({f"sweep {i}": 46 + i for i in range(6)})
        again = self.passing({"sweep 5": 58}, folder="dev")
        markdown, warnings = self.warnings(slow, again)
        self.assertEqual(len(warnings), ci_summary.NEAR_LISTED)
        self.assertIn("“sweep 5” passed in 58.0 s", warnings[0])
        self.assertIn("“sweep 4” passed in 50.0 s", warnings[1])
        self.assertTrue(warnings[-1].endswith(" 3 more near their time are in the job's summary."), warnings[-1])
        for i in range(6):
            self.assertEqual(markdown.count(f"“sweep {i}”"), 1)

    def test_the_budget_is_read_from_the_test_presets_and_the_allowance(self):
        budget, allowed = ci_summary.test_budget()
        self.assertIsInstance(budget, int, "cmake/native-presets.json's `tests` preset sets execution.timeout")
        assert isinstance(budget, (int, float))
        self.assertTrue(all(seconds > budget for seconds in allowed.values()))
        self.assertEqual(ci_summary.test_budget(Path(self.tmp.name) / "none", Path(self.tmp.name) / "none"), (None, {}))

    def test_each_suite_is_named_by_its_product_or_modules_build(self):
        self.assertEqual(ci_summary.suite_label(str(self.junit)), "kick-stencil")
        self.assertEqual(
            ci_summary.suite_label("D:/a/r/r/products/tract-form/build/windows-editor/junit.xml"), "tract-form"
        )
        self.assertEqual(ci_summary.suite_label("/w/modules/build-san/junit-san.xml"), "modules-san")
        self.assertEqual(ci_summary.suite_label("/w/modules/build/junit.xml"), "modules")
        self.assertEqual(ci_summary.command_data("a%b\nc"), "a%25b%0Ac")

    def test_missing_or_passing_results_say_what_happened(self):
        self.assertEqual(ci_summary.junit_report([]), ("### Tests\n\nNo JUnit results: the tests did not run.\n", []))
        self.junit.write_text(JUNIT.replace('status="fail"', 'status="run"').replace("<failure", "<properties"))
        self.assertIn("None of 3 tests failed: the step failed elsewhere", self.report("failure")[0])
        self.assertNotIn("None of 3 tests failed", self.report("success")[0])
        broken = Path(self.tmp.name) / "broken.xml"
        broken.write_text("<testsuite>")
        self.assertIn("unreadable JUnit file", ci_summary.junit_report([str(broken)])[0])
        broken.write_text('<testsuite tests="0" time="0"></testsuite>')
        self.assertIn("The JUnit file lists no tests.", ci_summary.junit_report([str(broken)])[0])

    def test_the_command_writes_the_step_summary_and_never_fails(self):
        summary = Path(self.tmp.name) / "summary.md"
        with unittest.mock.patch.dict(os.environ, {"GITHUB_STEP_SUMMARY": str(summary)}):
            self.assertEqual(ci_summary.main(["junit", str(Path(self.tmp.name) / "*" / "junit.xml")]), 0)
            with unittest.mock.patch("sys.stdout") as stdout:
                self.assertEqual(
                    ci_summary.main(
                        [
                            "junit",
                            "--outcome",
                            "failure",
                            str(Path(self.tmp.name) / "products" / "*" / "build" / "*" / "junit.xml"),
                        ]
                    ),
                    0,
                )
            self.assertIn("::notice title=tests::kick-stencil: tests=3", "".join(str(c) for c in stdout.mock_calls))
            with (
                unittest.mock.patch("ci_summary.junit_report", side_effect=RuntimeError("boom")),
                unittest.mock.patch("sys.stderr") as stderr,
            ):
                self.assertEqual(ci_summary.main(["junit", "x.xml"]), 0)
            self.assertIn("boom", "".join(str(c) for c in stderr.mock_calls))
        self.assertIn("the tests did not run", summary.read_text())
        self.assertIn("2 of 3 tests failed.", summary.read_text())

    def test_a_batch_gathers_its_tests_lines_into_one_notice(self):
        gathered = Path(self.tmp.name) / "tests-notices.txt"
        pattern = str(Path(self.tmp.name) / "products" / "*" / "build" / "*" / "junit.xml")
        env = {"GITHUB_STEP_SUMMARY": str(Path(self.tmp.name) / "summary.md"), "HBA_TESTS_NOTICES": str(gathered)}
        with unittest.mock.patch.dict(os.environ, env), unittest.mock.patch("sys.stdout") as stdout:
            self.assertEqual(ci_summary.main(["tests"]), 0, "nothing gathered yet")
            ci_summary.main(["junit", pattern])
            ci_summary.main(["junit", pattern])
        printed = "".join(str(c) for c in stdout.mock_calls)
        self.assertNotIn("::notice title=tests::", printed, "each step leaves its line in the file")
        self.assertIn("::error title=test budget::", printed, "errors are still printed where they happen")
        self.assertEqual(len(gathered.read_text().splitlines()), 2)
        notice = ci_summary.gathered_notice(str(gathered))
        assert notice is not None
        self.assertTrue(notice.startswith("::notice title=tests::kick-stencil: tests=3"))
        self.assertEqual(notice.count("%0A"), 1, "one notice, a line each")
        self.assertIsNone(ci_summary.gathered_notice(str(Path(self.tmp.name) / "none.txt")))
        self.assertIsNone(ci_summary.gathered_notice(None))
        self.assertEqual(ci_summary.gather(["::notice title=tests::x"], None), ["::notice title=tests::x"])


if __name__ == "__main__":
    unittest.main()
