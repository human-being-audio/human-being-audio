"""queue_status.py's verdict and issue over plain data, and its gh layer over recorded answers: no network."""

from __future__ import annotations

import contextlib
import datetime
import io
import json
import os
import subprocess
import tempfile
import unittest
from collections.abc import Sequence
from typing import ClassVar
from unittest import mock

import queue_status

NOW = datetime.datetime(2026, 12, 7, 5, 0, tzinfo=datetime.timezone.utc)


def at(minutes_ago):
    return (NOW - datetime.timedelta(minutes=minutes_ago)).strftime("%Y-%m-%dT%H:%M:%SZ")


def entry(number, position=1, state="AWAITING_CHECKS", enqueued=30):
    return {"position": position, "state": state, "number": number, "title": f"PR {number}", "enqueued": at(enqueued)}


def run(run_id, number=None, event="merge_group", status="in_progress", conclusion="", created=20, branch=None):
    branch = branch or f"gh-readonly-queue/main/pr-{number}-{run_id:040x}"
    return {
        "id": run_id,
        "event": event,
        "status": status,
        "conclusion": conclusion,
        "branch": branch,
        "created": at(created),
    }


def job(name, status="completed", conclusion="success", label="ubuntu-26.04", runner="GitHub Actions 7"):
    return {"name": name, "status": status, "conclusion": conclusion, "labels": [label], "runner": runner}


def unstarted(name, label="macos-26"):
    return job(name, conclusion="cancelled", label=label, runner="")


def pr(number, auto_merge=False, draft=False, base="main"):
    return {
        "number": number,
        "title": f"PR {number}",
        "branch": f"agent/pr-{number}",
        "base": base,
        "draft": draft,
        "auto_merge": auto_merge,
    }


def build(run_id, conclusion="success", status="completed", created=30, sha="c30858c9f27f", title="Web: press page"):
    return {
        "id": run_id,
        "event": "schedule",
        "status": status,
        "conclusion": conclusion,
        "branch": "main",
        "created": at(created),
        "sha": sha,
        "title": title,
    }


def snapshot(
    queue=(),
    last_merge=10,
    queue_runs=(),
    active_runs=(),
    open_prs=(),
    jobs=None,
    unread=(),
    main_runs=(),
    main_sha=None,
    actions="operational",
):
    return {
        "now": NOW,
        "last_merge": None if last_merge is None else NOW - datetime.timedelta(minutes=last_merge),
        "queue": None if queue is None else list(queue),
        "queue_runs": None if queue_runs is None else list(queue_runs),
        "active_runs": None if active_runs is None else list(active_runs),
        "open_prs": None if open_prs is None else list(open_prs),
        "jobs": dict(jobs or {}),
        "main_runs": None if main_runs is None else list(main_runs),
        "main_sha": main_sha,
        "actions": actions,
        "unread": list(unread),
    }


class VerdictTests(unittest.TestCase):
    def test_an_empty_queue_is_moving(self):
        self.assertEqual(queue_status.assess(snapshot(last_merge=600)).kind, "moving")

    def test_a_queue_building_on_its_own_runners_is_moving(self):
        mine = run(1, 270)
        verdict = queue_status.assess(
            snapshot(
                queue=[entry(270)],
                queue_runs=[mine],
                active_runs=[mine],
                jobs={
                    1: [
                        job("plan"),
                        job("tract-form · macOS", "in_progress", None, "macos-26"),
                        job("cutline · macOS", "queued", None, "macos-26"),
                    ]
                },
            )
        )
        self.assertEqual(verdict.kind, "moving")
        self.assertEqual(queue_status.EXIT[verdict.kind], 0)

    def test_pull_request_runs_holding_the_macos_runners_the_queue_waits_for(self):
        mine, theirs = run(1, 270), run(2, event="pull_request", branch="agent/everything")
        verdict = queue_status.assess(
            snapshot(
                queue=[entry(270)],
                queue_runs=[mine],
                active_runs=[mine, theirs],
                jobs={
                    1: [job("cutline · macOS", "queued", None, "macos-26")],
                    2: [job("hba-2x9 · macOS", "in_progress", None, "macos-26")],
                },
            )
        )
        self.assertEqual(verdict.kind, "waiting on runners")
        self.assertIn("agent/everything", verdict.reason)
        self.assertEqual(queue_status.EXIT[verdict.kind], 0)

    def test_a_pull_request_run_on_a_platform_the_queue_doesnt_wait_for_isnt_in_the_way(self):
        mine, theirs = run(1, 270), run(2, event="pull_request", branch="agent/linux")
        verdict = queue_status.assess(
            snapshot(
                queue=[entry(270)],
                queue_runs=[mine],
                active_runs=[mine, theirs],
                jobs={
                    1: [job("cutline · macOS", "queued", None, "macos-26")],
                    2: [job("cutline · Ubuntu x64", "in_progress", None)],
                },
            )
        )
        self.assertEqual(verdict.kind, "moving")

    def test_an_hour_without_a_merge_with_the_queue_waiting_is_stalled(self):
        mine = run(1, 270)
        stalled = queue_status.assess(
            snapshot(
                queue=[entry(270, enqueued=90), entry(271, 2, enqueued=70)],
                last_merge=60,
                queue_runs=[mine],
                active_runs=[mine],
                jobs={1: []},
            )
        )
        self.assertEqual(stalled.kind, "stalled")
        # On the owner's clock: NOW is 05:00 UTC, midnight in Boston.
        self.assertEqual(
            stalled.reason,
            "2 pull requests queued, the first since 2026-12-06 22:30 EST, and nothing "
            "merged to main since 2026-12-06 23:00 EST",
        )
        self.assertEqual(queue_status.EXIT[stalled.kind], 1)
        not_yet = queue_status.assess(
            snapshot(
                queue=[entry(270, enqueued=90)], last_merge=59, queue_runs=[mine], active_runs=[mine], jobs={1: []}
            )
        )
        self.assertEqual(not_yet.kind, "moving")

    def test_a_pull_request_queued_after_a_quiet_spell_has_an_hour_to_merge(self):
        # Measured over 2026-12-06 to 12-13: 23 of 27 stall alarms opened within the hour of an entry joining an idle
        # queue, 10 of them in its first minute.
        mine = run(1, 270)
        for enqueued, kind in ((1, "moving"), (59, "moving"), (60, "stalled")):
            with self.subTest(enqueued=enqueued):
                verdict = queue_status.assess(
                    snapshot(
                        queue=[entry(270, enqueued=enqueued)],
                        last_merge=600,
                        queue_runs=[mine],
                        active_runs=[mine],
                        jobs={1: []},
                    )
                )
                self.assertEqual(verdict.kind, kind)
        self.assertIsNone(queue_status.stalled_since(snapshot(queue=[], last_merge=600)))
        self.assertIsNone(queue_status.stalled_since(snapshot(queue=None)))
        self.assertIsNone(queue_status.stalled_since(snapshot(queue=[entry(270)], last_merge=None)))

    def test_an_empty_queue_never_stalls(self):
        self.assertEqual(queue_status.assess(snapshot(last_merge=24 * 60)).kind, "moving")

    def test_a_stall_names_the_pull_request_runs_holding_runners_the_queue_needs(self):
        mine, theirs = run(1, 270), run(2, event="pull_request", branch="agent/everything")
        verdict = queue_status.assess(
            snapshot(
                queue=[entry(270, enqueued=75)],
                last_merge=75,
                queue_runs=[mine],
                active_runs=[mine, theirs],
                jobs={
                    1: [job("cutline · macOS", "queued", None, "macos-26")],
                    2: [job("hba-2x9 · macOS", "in_progress", None, "macos-26")],
                },
            )
        )
        self.assertEqual(verdict.kind, "stalled")
        self.assertIn("agent/everything", verdict.action)

    def test_a_failed_job_in_a_queue_entrys_run_is_failing_and_named(self):
        mine = run(1, 270, status="in_progress")
        verdict = queue_status.assess(
            snapshot(
                queue=[entry(270)],
                queue_runs=[mine],
                active_runs=[mine],
                jobs={
                    1: [
                        job("plan"),
                        job("Studio PR checks", conclusion="failure"),
                        job("kick-stencil · Ubuntu x64", conclusion="failure"),
                    ]
                },
            )
        )
        self.assertEqual(verdict.kind, "failing")
        self.assertIn("#270", verdict.reason)
        self.assertIn("failed at kick-stencil · Ubuntu x64", verdict.reason)
        self.assertEqual(queue_status.EXIT[verdict.kind], 1)

    def test_an_entrys_run_from_before_it_was_queued_is_an_earlier_attempt(self):
        earlier = run(1, 270, status="completed", conclusion="failure", created=90)
        verdict = queue_status.assess(
            snapshot(
                queue=[entry(270, enqueued=5)], queue_runs=[earlier], jobs={1: [job("plan", conclusion="failure")]}
            )
        )
        self.assertEqual(verdict.kind, "moving")

    def test_a_failure_while_stalled_says_both(self):
        mine = run(1, 270, status="completed", conclusion="failure")
        verdict = queue_status.assess(
            snapshot(
                queue=[entry(270, enqueued=80)],
                last_merge=80,
                queue_runs=[mine],
                jobs={1: [job("plan", conclusion="failure")]},
            )
        )
        self.assertEqual(verdict.kind, "failing")
        self.assertIn("nothing merged to main since", verdict.reason)

    def test_an_ejected_pull_request_is_failing_and_names_its_first_failed_job(self):
        failed = run(1, 268, status="completed", conclusion="failure")
        verdict = queue_status.assess(
            snapshot(
                queue_runs=[failed],
                open_prs=[pr(268)],
                jobs={1: [job("plan", conclusion="failure"), job("Studio PR checks", conclusion="failure")]},
            )
        )
        self.assertEqual(verdict.kind, "failing")
        self.assertIn("#268 was ejected", verdict.reason)
        self.assertIn("failed at plan", verdict.reason)
        self.assertIn(
            "Ejected (open, auto-merge off, newest merge-group run failed):",
            queue_status.screen(
                snapshot(queue_runs=[failed], open_prs=[pr(268)], jobs={1: [job("plan", conclusion="failure")]}),
                verdict,
            ),
        )

    def test_a_pull_request_is_not_ejected_while_queued_waiting_for_auto_merge_parked_or_passing(self):
        failed = run(1, 268, status="completed", conclusion="failure", created=90)
        for case in (
            snapshot(queue=[entry(268, enqueued=5)], queue_runs=[failed]),
            snapshot(queue_runs=[failed], open_prs=[pr(268, auto_merge=True)]),
            snapshot(queue_runs=[failed], open_prs=[pr(268, draft=True)]),
            snapshot(queue_runs=[run(1, 268, status="completed", conclusion="cancelled")], open_prs=[pr(268)]),
            snapshot(
                queue_runs=[failed, run(2, 268, status="completed", conclusion="success", created=10)],
                open_prs=[pr(268)],
            ),
        ):
            with self.subTest(case=case):
                self.assertEqual(queue_status.assess(case).kind, "moving")

    def test_what_gh_couldnt_read_is_never_moving(self):
        for case in (
            snapshot(queue=None, unread=["the merge queue (gh api: HTTP 502)"]),
            snapshot(last_merge=None, unread=["the last merge to main (gh api: HTTP 502)"]),
            snapshot(active_runs=None, unread=["the running and waiting runs (gh run: timeout)"]),
        ):
            with self.subTest(case=case["unread"]):
                verdict = queue_status.assess(case)
                self.assertEqual(verdict.kind, "unreadable")
                self.assertIn("couldn't read", verdict.reason)
                self.assertEqual(queue_status.EXIT[verdict.kind], 2)
                self.assertNotIn("moving", queue_status.screen(case, verdict)[-1])

    def test_main_is_red_when_its_newest_build_failed_and_names_the_commit_and_jobs(self):
        for conclusion in ("failure", "timed_out"):
            with self.subTest(conclusion):
                case = snapshot(
                    main_runs=[build(9, created=90), build(10, conclusion, created=40)],
                    jobs={
                        10: [
                            job("kick-stencil · macOS", conclusion=conclusion, label="macos-26"),
                            job("Studio PR checks", conclusion="failure"),
                        ]
                    },
                )
                verdict = queue_status.assess(case)
                self.assertEqual(verdict.kind, "main is red")
                self.assertIn("c30858c9 (Web: press page)", verdict.reason)
                self.assertIn("failed at kick-stencil · macOS, Studio PR checks", verdict.reason)
                self.assertIn("fixes forward or reverts c30858c9", verdict.action)
                self.assertEqual(queue_status.EXIT[verdict.kind], 1)
                self.assertIn("Main: red since c30858c9", queue_status.screen(case, verdict))

    def test_a_later_passing_build_clears_main(self):
        verdict = queue_status.assess(snapshot(main_runs=[build(9, "failure", created=90), build(10, created=40)]))
        self.assertEqual(verdict.kind, "moving")

    def test_a_build_still_running_or_cancelled_does_not_clear_a_red_main(self):
        for later in (build(10, "", "in_progress", created=5), build(10, "cancelled", created=5)):
            with self.subTest(later["status"]):
                verdict = queue_status.assess(snapshot(main_runs=[build(9, "failure", created=40), later]))
                self.assertEqual(verdict.kind, "main is red")

    def test_a_build_of_main_whose_jobs_found_no_runner_gives_no_answer(self):
        starved = [
            job("plan"),
            unstarted("macos (cutline) / cutline · macOS plugin"),
            job("Studio PR checks", conclusion="failure"),
        ]
        after_green = snapshot(main_runs=[build(9, created=200), build(10, "failure", created=40)], jobs={10: starved})
        self.assertEqual(queue_status.assess(after_green).kind, "moving")
        self.assertIn(
            "Main: green (newest finished build, c30858c9, passed)",
            queue_status.screen(after_green, queue_status.assess(after_green)),
        )
        after_red = snapshot(
            main_runs=[build(9, "failure", created=200, sha="aaaaaaaa1111"), build(10, "failure", created=40)],
            jobs={10: starved},
        )
        self.assertIn("aaaaaaaa", queue_status.assess(after_red).reason)
        # A job that failed on a runner is an answer, whatever else found none; a job cancelled after a runner took
        # it (a timeout) still owes one, alone or beside jobs that found none.
        timed_out = job("cutline · macOS", conclusion="cancelled")
        for jobs in (
            [*starved, job("kick-stencil · Ubuntu x64", conclusion="failure")],
            [*starved, timed_out],
            [timed_out, job("Studio PR checks", conclusion="failure")],
        ):
            self.assertEqual(
                queue_status.assess(
                    snapshot(main_runs=[build(9, created=200), build(10, "failure", created=40)], jobs={10: jobs})
                ).kind,
                "main is red",
            )

    def test_a_queue_entry_put_out_for_want_of_a_runner_is_told_to_queue_again(self):
        gone = run(1, 293, status="completed", conclusion="failure")
        verdict = queue_status.assess(
            snapshot(
                queue_runs=[gone],
                open_prs=[pr(293)],
                jobs={
                    1: [
                        unstarted("macos (cutline) / cutline · macOS plugin"),
                        job("Studio PR checks", conclusion="failure"),
                    ]
                },
            )
        )
        self.assertEqual(verdict.kind, "failing")
        self.assertIn("#293 was ejected", verdict.reason)
        self.assertIn(
            "failed at macos (cutline) / cutline · macOS plugin (GitHub cancelled it before any runner "
            "took it: queue the pull request again)",
            verdict.reason,
        )

    def test_a_stall_during_a_github_outage_says_so(self):
        mine = run(1, 270)
        case = snapshot(
            queue=[entry(270, enqueued=75)],
            last_merge=75,
            queue_runs=[mine],
            active_runs=[mine],
            jobs={1: []},
            actions="major_outage",
        )
        verdict = queue_status.assess(case)
        self.assertEqual(verdict.kind, "stalled")
        self.assertIn("GitHub reports Actions major outage", verdict.action)
        self.assertIn("close and reopen any pull request that got no run", verdict.action)
        self.assertTrue(queue_status.screen(case, verdict)[1].startswith("GitHub Actions: major outage"))
        for fine in ("operational", None):
            calm = snapshot(actions=fine)
            self.assertFalse(
                any("GitHub Actions" in line for line in queue_status.screen(calm, queue_status.assess(calm)))
            )

    def test_mains_build_is_due_two_hours_after_the_newest_when_its_head_is_unbuilt(self):
        head, old = "f" * 40, "c30858c9f27f"
        due = queue_status.main_build_due
        self.assertTrue(due(snapshot(main_runs=[build(9, created=120, sha=old)], main_sha=head)))
        self.assertFalse(due(snapshot(main_runs=[build(9, created=119, sha=old)], main_sha=head)))
        self.assertFalse(due(snapshot(main_runs=[build(9, created=300, sha=head)], main_sha=head)))
        self.assertFalse(due(snapshot(main_runs=[build(9, "failure", created=300, sha=head)], main_sha=head)))
        # One building or waiting already holds the newest commits; unread, there is nothing to go on.
        self.assertFalse(
            due(
                snapshot(
                    main_runs=[build(9, created=300, sha=old), build(10, "", "queued", created=200, sha=old)],
                    main_sha=head,
                )
            )
        )
        self.assertFalse(due(snapshot(main_runs=[build(9, created=300, sha=old)])))
        self.assertFalse(due(snapshot(main_runs=None, main_sha=head)))
        self.assertFalse(due(snapshot(main_runs=[], main_sha=head)))
        self.assertFalse(
            due(snapshot(main_runs=[build(9, created=300, sha=old)], main_sha=head, actions="major_outage"))
        )
        # A build of the head that was cancelled, or whose jobs found no runner, hasn't built it.
        self.assertTrue(due(snapshot(main_runs=[build(9, "cancelled", created=150, sha=head)], main_sha=head)))
        self.assertTrue(
            due(
                snapshot(
                    main_runs=[build(9, "failure", created=150, sha=head)],
                    main_sha=head,
                    jobs={9: [unstarted("hba-2x9 · macOS"), job("Studio PR checks", conclusion="failure")]},
                )
            )
        )

    def test_mains_build_waits_for_an_empty_queue_up_to_six_hours(self):
        head, old = "f" * 40, "c30858c9f27f"
        due = queue_status.main_build_due
        for queue in ([entry(397)], None):
            self.assertFalse(due(snapshot(queue=queue, main_runs=[build(9, created=359, sha=old)], main_sha=head)))
            self.assertTrue(due(snapshot(queue=queue, main_runs=[build(9, created=360, sha=old)], main_sha=head)))
        self.assertTrue(due(snapshot(queue=[], main_runs=[build(9, created=120, sha=old)], main_sha=head)))

    def test_the_screen_says_when_mains_head_has_no_finished_build(self):
        case = snapshot(main_runs=[build(9, created=200)], main_sha="f" * 40)
        self.assertIn(
            "  main's head ffffffff has no finished build; the newest started 200 minutes ago",
            queue_status.screen(case, queue_status.assess(case)),
        )
        built = snapshot(main_runs=[build(9, created=200, sha="f" * 40)], main_sha="f" * 40)
        self.assertFalse(
            any("no finished build" in line for line in queue_status.screen(built, queue_status.assess(built)))
        )

    def test_main_is_red_outranks_a_failing_and_stalled_queue(self):
        failed = run(1, 270, status="completed", conclusion="failure")
        verdict = queue_status.assess(
            snapshot(
                queue=[entry(270)],
                last_merge=90,
                queue_runs=[failed],
                jobs={1: [job("plan", conclusion="failure")]},
                main_runs=[build(9, "failure")],
            )
        )
        self.assertEqual(verdict.kind, "main is red")

    def test_the_screen_ends_with_the_verdict_and_the_next_action(self):
        verdict = queue_status.assess(snapshot())
        self.assertRegex(queue_status.screen(snapshot(), verdict)[-1], r"^Verdict: moving: .+\. Next: .+\.$")

    def test_the_screen_tells_the_time_on_the_owners_clock(self):
        case = snapshot(last_merge=10)
        self.assertEqual(
            queue_status.screen(case, queue_status.assess(case))[0], "Last merge to main: 10 minutes ago (23:50 EST)"
        )


class IssueTests(unittest.TestCase):
    URL = "https://github.test/runs/1"
    STALLED = queue_status.Verdict("stalled", "2 pull requests queued and nothing merged to main since x", "act")

    def test_a_first_alarm_opens_the_issue(self):
        other: queue_status.IssueInfo = {"number": 3, "title": "Store watch: the store needs attention", "body": ""}
        self.assertEqual(
            queue_status.issue_commands(self.STALLED, [other], self.URL),
            [("issue", "create", "--title", "Merge queue: stalled", "--body", queue_status.issue_body(self.STALLED))],
        )

    def test_the_same_verdict_notifies_once(self):
        issue: queue_status.IssueInfo = {
            "number": 7,
            "title": "Merge queue: stalled",
            "body": queue_status.issue_body(self.STALLED).strip(),
        }
        self.assertEqual(queue_status.issue_commands(self.STALLED, [issue], self.URL), [])

    def test_a_changed_verdict_updates_the_issue_and_comments(self):
        issue: queue_status.IssueInfo = {
            "number": 7,
            "title": "Merge queue: stalled",
            "body": queue_status.issue_body(self.STALLED),
        }
        failing = queue_status.Verdict("failing", "#270 in the queue: its merge-group run failed at plan", "fix")
        # The comment is what notifies, and a run that finds the issue up to date sends none: were the edit first, a
        # comment that failed after it would never be sent.
        comment, edit = queue_status.issue_commands(failing, [issue], self.URL)
        self.assertEqual(
            edit,
            ("issue", "edit", "7", "--title", "Merge queue: failing", "--body", queue_status.issue_body(failing)),
        )
        self.assertEqual(comment[:3], ("issue", "comment", "7"))
        self.assertIn("failed at plan", comment[4])
        self.assertIn(self.URL, comment[4])

    def test_a_red_main_opens_the_same_single_issue(self):
        red = queue_status.Verdict("main is red", "main's build of c30858c9 (x) failed at plan", "revert")
        self.assertEqual(
            queue_status.issue_commands(red, [], self.URL)[0][:4],
            ("issue", "create", "--title", "Merge queue: main is red"),
        )
        issue: queue_status.IssueInfo = {
            "number": 7,
            "title": "Merge queue: stalled",
            "body": queue_status.issue_body(self.STALLED),
        }
        self.assertEqual(
            [command[:3] for command in queue_status.issue_commands(red, [issue], self.URL)],
            [("issue", "comment", "7"), ("issue", "edit", "7")],
        )

    def test_moving_again_closes_the_issue_and_waiting_on_runners_does_too(self):
        issue: queue_status.IssueInfo = {"number": 7, "title": "Merge queue: stalled", "body": "old"}
        for kind in ("moving", "waiting on runners"):
            verdict = queue_status.Verdict(kind, "the queue is empty", "nothing to do")
            commands = queue_status.issue_commands(verdict, [issue], self.URL)
            self.assertEqual([command[:3] for command in commands], [("issue", "close", "7")])
            self.assertEqual(queue_status.issue_commands(verdict, [], self.URL), [])

    def test_an_unreadable_queue_leaves_the_issue_as_it_is(self):
        issue: queue_status.IssueInfo = {"number": 7, "title": "Merge queue: stalled", "body": "old"}
        verdict = queue_status.Verdict("unreadable", "couldn't read the merge queue", "retry")
        self.assertEqual(queue_status.issue_commands(verdict, [issue], self.URL), [])

    def test_a_dry_run_runs_no_issue_command(self):
        calls = []

        def gh(*args):
            calls.append(args)
            return "[]"

        printed = io.StringIO()
        with contextlib.redirect_stdout(printed):
            queue_status.keep_issue(self.STALLED, "o/r", self.URL, dry_run=True, run=gh)
        self.assertEqual([call[:2] for call in calls], [("issue", "list")])
        self.assertTrue(
            printed.getvalue().startswith("Would run: gh issue create -R o/r --title 'Merge queue: stalled'")
        )


class BuildMainTests(unittest.TestCase):
    DUE: ClassVar[dict[str, object]] = dict(main_runs=[build(9, created=180)], main_sha="f" * 40)

    def start(self, case, dry_run=False, fails=False, listed_after=1):
        calls, waits, printed = [], [], io.StringIO()

        def gh(*args):
            calls.append(args)
            if fails:
                raise queue_status.GhError("gh workflow run: HTTP 403")
            if args[:2] == ("run", "list"):
                # Before the new run is listed, the newest is an older one.
                return json.dumps([{"createdAt": at(-1 if len(waits) >= listed_after else 500)}])
            return ""

        with contextlib.redirect_stdout(printed), contextlib.redirect_stderr(printed):
            started = queue_status.start_main_build(case, "o/r", dry_run, run=gh, wait=waits.append)
        return started, calls, printed.getvalue()

    def test_a_due_build_is_started_on_main_and_waited_for_until_github_lists_it(self):
        started, calls, said = self.start(snapshot(**self.DUE), listed_after=3)
        self.assertTrue(started)
        self.assertEqual(calls[0], ("workflow", "run", "native.yml", "-R", "o/r", "--ref", "main"))
        self.assertEqual([call[:2] for call in calls[1:]], [("run", "list")] * 3)
        self.assertIn("Started main's build of ffffffff", said)

    def test_a_started_build_github_never_lists_is_reported(self):
        started, calls, said = self.start(snapshot(**self.DUE), listed_after=99)
        self.assertFalse(started)
        self.assertEqual(len(calls), 1 + queue_status.BUILD_LISTED_TRIES)
        self.assertIn("GitHub lists no such run 30 seconds later", said)

    def test_nothing_starts_when_no_build_is_due_or_on_a_dry_run(self):
        self.assertEqual(self.start(snapshot(main_runs=[build(9, created=30)], main_sha="f" * 40))[:2], (True, []))
        started, calls, said = self.start(snapshot(**self.DUE), dry_run=True)
        self.assertEqual((started, calls), (True, []))
        self.assertIn("Would run: gh workflow run native.yml -R o/r --ref main", said)

    def test_a_build_that_couldnt_be_started_is_reported(self):
        started, _, said = self.start(snapshot(**self.DUE), fails=True)
        self.assertFalse(started)
        self.assertIn("Couldn't start main's build of ffffffff: gh workflow run: HTTP 403", said)


def daily(created, conclusion="success", status="completed", workflow="bundle.yml"):
    return {
        "id": created,
        "event": "schedule",
        "status": status,
        "conclusion": conclusion,
        "branch": "main",
        "created": at(created),
        "sha": "c30858c9f27f",
        "title": workflow,
    }


class DailyTests(unittest.TestCase):
    """GitHub started the bundle's and Store watch's timers 7 to 17 hours late (2026-12-06 to 12-13)."""

    def case(self, bundle=(), store=(), **kwargs):
        found = snapshot(**kwargs)
        found["daily"] = {
            "bundle.yml": None if bundle is None else list(bundle),
            "store-watch.yml": None if store is None else list(store),
        }
        return found

    def test_a_workflow_whose_newest_run_started_a_day_ago_is_due(self):
        day = queue_status.DAILY_MINUTES
        self.assertEqual(queue_status.daily_due(self.case([daily(day)], [daily(day - 1)], queue=[])), ["bundle.yml"])
        self.assertEqual(
            queue_status.daily_due(self.case([daily(day - 1)], [daily(day, "failure")], queue=[])), ["store-watch.yml"]
        )

    def test_a_manual_bundle_only_blocks_the_nightly_check_while_running(self):
        day = queue_status.DAILY_MINUTES
        for title in ("Qualify All Plugins on sale from main", "Deliver All Plugins 2027 from main"):
            manual = daily(5)
            manual.update(event="workflow_dispatch", title=title)
            for status in ("queued", "in_progress", "completed"):
                with self.subTest(title=title, status=status):
                    runs = [dict(manual, status=status), daily(day)]
                    self.assertEqual(
                        queue_status.daily_due(self.case(runs, queue=[])),
                        ["bundle.yml"] if status == "completed" else [],
                    )
            self.assertIn("24 hours ago", queue_status.daily_line("bundle.yml", [manual, daily(day)], NOW))
            self.assertEqual(queue_status.daily_due(self.case([manual], queue=[])), [])
            nightly = dict(manual, title="Keep All Plugins current")
            self.assertEqual(queue_status.daily_due(self.case([manual, nightly, daily(day)], queue=[])), [])
            self.assertEqual(queue_status.daily_due(self.case([], [manual, daily(day)], queue=[])), [])

    def test_one_running_or_waiting_unread_or_never_run_is_not_started(self):
        day = queue_status.DAILY_MINUTES
        for runs in (
            [daily(day + 60), daily(10, "", "queued")],
            [daily(day + 60), daily(5, "", "in_progress")],
            None,
            [],
        ):
            with self.subTest(runs=runs):
                self.assertEqual(queue_status.daily_due(self.case(runs, runs, queue=[])), [])
        self.assertEqual(
            queue_status.daily_due(self.case([daily(day)], [daily(day)], queue=[], actions="major_outage")), []
        )

    def test_the_bundle_yields_to_a_waiting_queue_and_store_watch_does_not(self):
        day, yields = queue_status.DAILY_MINUTES, queue_status.MAIN_YIELDS_MINUTES
        for queue in ([entry(400)], None):
            with self.subTest(queue=queue):
                self.assertEqual(
                    queue_status.daily_due(self.case([daily(day + yields - 1)], [daily(day)], queue=queue)),
                    ["store-watch.yml"],
                )
                self.assertEqual(
                    queue_status.daily_due(self.case([daily(day + yields)], [], queue=queue)), ["bundle.yml"]
                )

    def test_a_due_workflow_is_started_on_main_as_its_timer_would(self):
        calls, printed = [], io.StringIO()

        def gh(*args):
            calls.append(args)
            return json.dumps([{"createdAt": at(-1)}]) if args[:2] == ("run", "list") else ""

        day = queue_status.DAILY_MINUTES
        with contextlib.redirect_stdout(printed):
            started = queue_status.start_daily(
                self.case([daily(day + 120)], [daily(day)], queue=[]), "o/r", False, run=gh, wait=lambda seconds: None
            )
        self.assertTrue(started)
        dispatched = [call for call in calls if call[:2] == ("workflow", "run")]
        self.assertEqual(
            dispatched,
            [
                ("workflow", "run", "bundle.yml", "-R", "o/r", "--ref", "main", "-f", "nightly=true"),
                ("workflow", "run", "store-watch.yml", "-R", "o/r", "--ref", "main"),
            ],
        )
        self.assertIn("Started bundle.yml, whose newest daily check on main started 26 hours ago.", printed.getvalue())

    def test_the_screen_says_when_each_daily_workflow_last_started(self):
        case = self.case([daily(25 * 60, "failure")], None)
        self.assertIn(
            "Daily runs: bundle.yml started 25 hours ago (failure); store-watch.yml unread",
            queue_status.screen(case, queue_status.assess(case)),
        )


class ReadTests(unittest.TestCase):
    def answers(self, failing=(), merged=(), main_runs=(), jobs=None, prs=()):
        queue = {
            "data": {
                "repository": {
                    "mergeQueue": {
                        "entries": {
                            "nodes": [
                                {
                                    "position": 1,
                                    "state": "AWAITING_CHECKS",
                                    "enqueuedAt": at(30),
                                    "pullRequest": {"number": 270, "title": "PR 270"},
                                }
                            ]
                        }
                    }
                }
            }
        }
        merge_runs = [
            {
                "databaseId": 1,
                "event": "merge_group",
                "status": "in_progress",
                "conclusion": "",
                "headBranch": "gh-readonly-queue/main/pr-270-abc",
                "createdAt": at(20),
            }
        ]

        def gh(*args):
            key = " ".join(args[:2])
            if key in failing:
                raise queue_status.GhError(f"gh {key}: HTTP 502")
            if args[:2] == ("api", "graphql"):
                return json.dumps(queue)
            if args[1].endswith("/commits/main/pulls"):
                return json.dumps([{"number": 269, "merged_at": when} for when in merged])
            if args[1].endswith("/commits/main"):
                return "f00dfeed\n" if "--jq" in args else json.dumps({"commit": {"committer": {"date": at(15)}}})
            if args[:2] == ("run", "list"):
                if "merge_group" in args or "in_progress" in args:
                    return json.dumps(merge_runs)
                if "bundle.yml" in args:
                    return json.dumps(
                        [
                            {
                                "databaseId": 5,
                                "event": "schedule",
                                "status": "completed",
                                "conclusion": "failure",
                                "headBranch": "main",
                                "createdAt": at(1500),
                            }
                        ]
                    )
                if "store-watch.yml" in args:
                    raise queue_status.GhError("gh run list: HTTP 502")
                if "--workflow" in args:
                    return json.dumps(list(main_runs))
                return "[]"
            for run_id, rows in (jobs or {}).items():
                if f"/actions/runs/{run_id}/jobs" in args[1]:
                    return "\n".join(json.dumps(row) for row in rows)
            if args[:2] == ("pr", "list"):
                return json.dumps(list(prs))
            if "/actions/runs/1/jobs" in args[1]:
                return "\n".join(
                    json.dumps(j)
                    for j in [
                        {"name": "plan", "status": "completed", "conclusion": "success", "labels": ["ubuntu-26.04"]},
                        {"name": "cutline · macOS", "status": "queued", "conclusion": None, "labels": ["macos-26"]},
                    ]
                )
            raise AssertionError(args)

        return gh

    def test_gh_answers_become_the_snapshot(self):
        data = queue_status.read("o/r", NOW, self.answers())
        self.assertEqual(data["unread"], [])
        self.assertEqual(data["last_merge"], NOW - datetime.timedelta(minutes=15))
        self.assertEqual(data["main_sha"], "f00dfeed")
        assert data["queue"] is not None
        self.assertEqual([e["number"] for e in data["queue"]], [270])
        self.assertEqual(queue_status.tally(data["jobs"][1]), {"macOS": [0, 1]})
        self.assertEqual(queue_status.assess(data).kind, "moving")
        # A daily workflow that can't be read is only not started: it doesn't make the queue unreadable.
        daily = data.get("daily")
        assert daily is not None and daily["bundle.yml"] is not None
        self.assertEqual([run["id"] for run in daily["bundle.yml"]], [5])
        self.assertIsNone(daily["store-watch.yml"])

    def test_the_last_merge_is_when_the_pull_request_merged_not_when_the_queue_dated_its_commit(self):
        # The fake dates main's commit 15 minutes ago; its pull request landed 2 minutes ago.
        data = queue_status.read("o/r", NOW, self.answers(merged=[at(2)]))
        self.assertEqual(data["unread"], [])
        self.assertEqual(data["last_merge"], NOW - datetime.timedelta(minutes=2))
        unmerged = queue_status.read("o/r", NOW, self.answers(merged=[None]))
        self.assertEqual(unmerged["last_merge"], NOW - datetime.timedelta(minutes=15))

    def test_a_failed_build_of_main_whose_jobs_could_not_be_read_is_not_believed(self):
        broken = {
            "databaseId": 12,
            "event": "schedule",
            "status": "completed",
            "conclusion": "failure",
            "headBranch": "main",
            "createdAt": at(40),
            "headSha": "c" * 40,
            "displayTitle": "A merge",
        }
        answers = self.answers(main_runs=[broken])

        def gh(*args):
            if "actions/runs/12/jobs" in " ".join(args):
                raise queue_status.GhError("gh api: HTTP 502")
            return answers(*args)

        verdict = queue_status.assess(queue_status.read("o/r", NOW, gh))
        self.assertEqual(verdict.kind, "unreadable")
        self.assertIn("the jobs of run 12", verdict.reason)
        self.assertEqual(queue_status.issue_commands(verdict, [], "u"), [])

    def test_a_failed_build_of_main_is_read_until_one_gives_an_answer(self):
        def row(run_id, conclusion, created, sha, event="schedule"):
            return {
                "databaseId": run_id,
                "event": event,
                "status": "completed",
                "conclusion": conclusion,
                "headBranch": "main",
                "createdAt": at(created),
                "headSha": sha,
                "displayTitle": "A merge",
            }

        gate = {
            "name": "Studio PR checks",
            "status": "completed",
            "conclusion": "failure",
            "labels": ["ubuntu-26.04"],
            "runner": "GitHub Actions 7",
        }
        starved = [
            {
                "name": "hba-2x9 · macOS",
                "status": "completed",
                "conclusion": "cancelled",
                "labels": ["macos-26"],
                "runner": "",
            },
            gate,
        ]
        broke = [
            {
                "name": "kick-stencil · Ubuntu x64",
                "status": "completed",
                "conclusion": "failure",
                "labels": ["ubuntu-26.04"],
                "runner": "GitHub Actions 8",
            },
            gate,
        ]
        # A fork's pull request from its own branch "main" is listed among main's builds, and is none of them.
        runs = [
            row(13, "success", 5, "d" * 40, "pull_request"),
            row(12, "failure", 40, "c" * 40),
            row(11, "failure", 160, "b" * 40),
            row(10, "success", 300, "a" * 40),
        ]
        data = queue_status.read("o/r", NOW, self.answers(main_runs=runs, jobs={12: starved, 11: broke}))
        self.assertEqual(data["unread"], [])
        self.assertEqual(sorted(data["jobs"]), [1, 11, 12])
        assert data["main_runs"] is not None
        self.assertEqual([build["id"] for build in data["main_runs"]], [12, 11, 10])
        verdict = queue_status.assess(data)
        self.assertEqual(verdict.kind, "main is red")
        self.assertIn("bbbbbbbb", verdict.reason)
        self.assertIn("failed at kick-stencil · Ubuntu x64, Studio PR checks", verdict.reason)

    def test_a_gh_failure_is_named_and_the_verdict_is_unreadable(self):
        data = queue_status.read("o/r", NOW, self.answers(failing={"api graphql"}))
        self.assertIsNone(data["queue"])
        self.assertIn("the merge queue (gh api graphql: HTTP 502)", data["unread"])
        self.assertEqual(queue_status.assess(data).kind, "unreadable")

    def test_an_open_pull_request_is_read_with_the_branch_it_merges_into(self):
        listed = {
            "number": 402,
            "title": "Resolvent 2",
            "headRefName": "agent/resolvent",
            "baseRefName": "main",
            "isDraft": False,
            "autoMergeRequest": None,
        }
        data = queue_status.read("o/r", NOW, self.answers(prs=[listed]))
        self.assertEqual(
            data["open_prs"],
            [
                {
                    "number": 402,
                    "title": "Resolvent 2",
                    "branch": "agent/resolvent",
                    "base": "main",
                    "draft": False,
                    "auto_merge": False,
                }
            ],
        )


class FakeGit:
    """git's answers to find_conflicts(): each head merged onto main is the tree "tree-<n>" unless it conflicts with
    main, `changes` is what each tree changes, and `clashes` the paths where two trees conflict."""

    def __init__(self, changes, clashes=None, with_main=(), shallow=False, fails=None):
        self.changes, self.clashes, self.with_main = changes, clashes or {}, set(with_main)
        self.shallow, self.fails, self.calls = shallow, fails, []

    def __call__(self, *args, ok=(0,)):
        self.calls.append(args)
        if args[0] == self.fails:
            raise queue_status.GitError(f"git {args[0]}: fatal: unable to access the remote")
        if args[0] == "rev-parse":
            return 0, "true\n" if self.shallow else "false\n"
        if args[0] == "fetch":
            return 0, ""
        if args[0] == "diff-tree":
            return 0, "".join(path + "\0" for path in sorted(self.changes[int(args[-1][5:])]))
        ours, theirs = args[-2:]
        if ours == "refs/queue-watch/main":
            number = int(theirs.rsplit("/", 1)[1])
            if number in self.with_main:
                return 1, f"conflicted-{number}\0CMakeLists.txt\0"
            return 0, f"tree-{number}\0"
        paths = self.clashes.get((int(ours[5:]), int(theirs[5:])), ())
        return int(bool(paths)), "".join(part + "\0" for part in [f"merged-{ours}-{theirs}", *paths])

    def merges_between_pull_requests(self):
        return [
            args[-2:] for args in self.calls if args[0] == "merge-tree" and "--merge-base=refs/queue-watch/main" in args
        ]


MODULATION, ENGINE = "products/resolvent/core/include/cn/modulation.h", "products/resolvent/engine/src/engine.cpp"


class FindConflictsTests(unittest.TestCase):
    def test_ready_pull_requests_into_main_are_merged_onto_main_and_paired_where_they_share_a_path(self):
        fake = FakeGit(
            changes={
                391: {MODULATION, ENGINE, "factory/quality/repo_rules.py"},
                402: {MODULATION, ENGINE, "products/resolvent/README.md"},
                404: {"factory/release/queue_status.py"},
            },
            clashes={(391, 402): [MODULATION, ENGINE]},
            with_main=[410],
            shallow=True,
        )
        open_prs = [pr(391, auto_merge=True), pr(402), pr(404), pr(384, draft=True), pr(56, base="feat/stage"), pr(410)]
        found = queue_status.find_conflicts(snapshot(queue=[entry(391)], open_prs=open_prs), run=fake)
        fetch = next(call for call in fake.calls if call[0] == "fetch")
        self.assertIn("--unshallow", fetch)
        self.assertEqual(
            [part for part in fetch if part.startswith("+")],
            [
                "+refs/heads/main:refs/queue-watch/main",
                "+refs/pull/391/head:refs/queue-watch/pull/391",
                "+refs/pull/402/head:refs/queue-watch/pull/402",
                "+refs/pull/404/head:refs/queue-watch/pull/404",
                "+refs/pull/410/head:refs/queue-watch/pull/410",
            ],
        )
        self.assertEqual(fake.merges_between_pull_requests(), [("tree-391", "tree-402")])
        self.assertIsNone(found["unread"])
        self.assertEqual(found["with_main"], [410])
        self.assertEqual(found["checked"], [391, 402, 404])
        assert found["pairs"] is not None
        [pair] = found["pairs"]
        self.assertEqual(
            (pair.first["number"], pair.later["number"], pair.why, pair.files),
            (391, 402, "it is in the merge queue", (MODULATION, ENGINE)),
        )

    def test_pull_requests_that_share_a_path_and_merge_cleanly_are_no_pair(self):
        fake = FakeGit(changes={404: {"factory/release/queue_status.py"}, 405: {"factory/release/queue_status.py"}})
        found = queue_status.find_conflicts(snapshot(open_prs=[pr(404), pr(405)]), run=fake)
        self.assertEqual(fake.merges_between_pull_requests(), [("tree-404", "tree-405")])
        self.assertNotIn("--unshallow", next(call for call in fake.calls if call[0] == "fetch"))
        self.assertEqual((found["pairs"], found["checked"]), ([], [404, 405]))

    def test_what_git_or_gh_couldnt_read_leaves_the_pairs_unread(self):
        found = queue_status.find_conflicts(snapshot(open_prs=[pr(402)]), run=FakeGit({}, fails="fetch"))
        self.assertEqual((found["pairs"], found["checked"]), (None, []))
        assert found["unread"] is not None
        self.assertIn("unable to access the remote", found["unread"])
        unread = queue_status.find_conflicts(snapshot(open_prs=None), run=FakeGit({}))
        self.assertEqual(unread["unread"], "the open pull requests are unread")
        refused = queue_status.find_conflicts(
            snapshot(open_prs=[pr(402)]),
            run=lambda *args, ok=(0,): (1, "") if args[0] == "merge-tree" else FakeGit({})(*args, ok=ok),
        )
        self.assertEqual(
            refused["unread"], "git merge-tree: couldn't merge refs/queue-watch/pull/402 into refs/queue-watch/main"
        )

    def test_an_unread_merge_queue_leaves_the_pairs_unread_since_it_decides_which_lands_first(self):
        fake = FakeGit({})
        found = queue_status.find_conflicts(snapshot(queue=None, open_prs=[pr(391), pr(402)]), run=fake)
        self.assertEqual((found["pairs"], found["checked"], fake.calls), (None, [], []))
        assert found["unread"] is not None
        self.assertIn("the merge queue is unread", found["unread"])

    def test_pairs_are_found_with_git_itself_and_a_branch_behind_main_is_not_blamed_for_mains_changes(self):
        with tempfile.TemporaryDirectory() as folder:
            clone = PullRequestRepository(folder).clone
            found = queue_status.find_conflicts(
                snapshot(open_prs=[pr(number, auto_merge=number == 12) for number in (11, 12, 13, 14, 15, 17)]),
                run=lambda *args, ok=(0,): queue_status.git("-C", clone, *args, ok=ok),
            )
            # Merged head to head, #14 (behind main, against main's own change) would be blamed on #17.
            naive = queue_status.merge_tree(
                "refs/queue-watch/pull/14",
                "refs/queue-watch/pull/17",
                run=lambda *args, ok=(0,): queue_status.git("-C", clone, *args, ok=ok),
            )
        self.assertEqual(naive[1], ["c.txt"])
        self.assertIsNone(found["unread"])
        self.assertEqual((found["with_main"], found["checked"]), ([14], [11, 12, 13, 15, 17]))
        assert found["pairs"] is not None
        self.assertEqual(
            [(pair.first["number"], pair.later["number"], pair.why, pair.files) for pair in found["pairs"]],
            [(12, 11, "auto-merge is on for it", ("a.txt",))],
        )


class PullRequestRepository:
    """A shallow clone of a bare repository whose refs/pull/<n>/head are pull requests, like GitHub's: #12 and #14
    branch from main before main changed c.txt's first line, the rest after it."""

    def __init__(self, folder):
        self.env = {
            **os.environ,
            "GIT_CONFIG_GLOBAL": os.devnull,
            "GIT_CONFIG_NOSYSTEM": "1",
            "GIT_AUTHOR_NAME": "t",
            "GIT_AUTHOR_EMAIL": "t@example.test",
            "GIT_COMMITTER_NAME": "t",
            "GIT_COMMITTER_EMAIL": "t@example.test",
        }
        origin, self.work, self.clone = (os.path.join(folder, name) for name in ("origin.git", "work", "clone"))
        self.made = False
        self.git(folder, "init", "--quiet", "--bare", origin)
        self.git(folder, "init", "--quiet", "--initial-branch=main", self.work)
        lines = [f"line {n}" for n in range(1, 11)]
        self.commit("main", {"a.txt": lines, "c.txt": lines})
        self.commit("12", {"a.txt": self.edit(lines, 2, "two by 12")}, start="main")
        self.commit("14", {"c.txt": self.edit(lines, 1, "one by 14")}, start="main")
        self.commit("main", {"c.txt": self.edit(lines, 1, "one on main")})
        self.commit("11", {"a.txt": self.edit(lines, 2, "two by 11")}, start="main")
        self.commit("13", {"b.txt": ["new"]}, start="main")
        self.commit("15", {"a.txt": self.edit(lines, 9, "nine by 15")}, start="main")
        self.commit("17", {"c.txt": self.edit(self.edit(lines, 1, "one on main"), 9, "nine by 17")}, start="main")
        self.git(
            self.work,
            "push",
            "--quiet",
            origin,
            "main:refs/heads/main",
            *(f"{n}:refs/pull/{n}/head" for n in (11, 12, 13, 14, 15, 17)),
        )
        self.git(folder, "clone", "--quiet", "--depth=1", f"file://{origin}", self.clone)

    @staticmethod
    def edit(lines, number, text):
        return [*lines[: number - 1], text, *lines[number:]]

    def commit(self, branch, files, start=None):
        if start:
            self.git(self.work, "checkout", "--quiet", "-b", branch, start)
        elif self.made:
            self.git(self.work, "checkout", "--quiet", branch)
        self.made = True
        for name, lines in files.items():
            with open(os.path.join(self.work, name), "w") as stream:
                stream.write("\n".join(lines) + "\n")
        self.git(self.work, "add", "--all")
        self.git(self.work, "commit", "--quiet", "--no-gpg-sign", "-m", branch)

    def git(self, folder, *args):
        subprocess.run(["git", "-C", folder, *args], check=True, env=self.env, capture_output=True)


class GoesFirstTests(unittest.TestCase):
    def first(self, a: queue_status.PrInfo, b: queue_status.PrInfo, queue: Sequence[int] = ()):
        positions = {number: position for position, number in enumerate(queue, 1)}
        found = queue_status.goes_first(a, b, positions)
        self.assertEqual(queue_status.goes_first(b, a, positions), found)
        return found[0]["number"], found[1]["number"], found[2]

    def test_one_in_the_merge_queue_lands_first_then_one_with_auto_merge_then_the_older(self):
        self.assertEqual(
            self.first(pr(391, auto_merge=True), pr(402), queue=[402]), (402, 391, "it is in the merge queue")
        )
        self.assertEqual(
            self.first(pr(391, auto_merge=True), pr(402, auto_merge=True), queue=[402, 391]),
            (402, 391, "it is ahead in the merge queue"),
        )
        self.assertEqual(self.first(pr(391), pr(402, auto_merge=True)), (402, 391, "auto-merge is on for it"))
        self.assertEqual(
            self.first(pr(391, auto_merge=True), pr(402, auto_merge=True)),
            (391, 402, "auto-merge is on for both and it is older"),
        )
        self.assertEqual(self.first(pr(402), pr(391)), (391, 402, "it is older"))

    def test_only_pull_requests_that_change_a_common_path_are_merged_with_each_other(self):
        changes = {
            402: {MODULATION, ENGINE},
            391: {MODULATION},
            405: {"queue_status.py"},
            404: {"queue_status.py", "native.yml"},
            7: set(),
        }
        self.assertEqual(queue_status.overlapping(changes), [(391, 402), (404, 405)])

    def test_a_file_one_changes_where_the_other_changes_a_directory_is_tried_and_a_common_folder_isnt(self):
        self.assertEqual(queue_status.overlapping({1: {"docs/notes"}, 2: {"docs/notes/today.md"}}), [(1, 2)])
        self.assertEqual(
            queue_status.overlapping({1: {"products/kick-stencil/a.h"}, 2: {"products/kick-stencil/b.h"}}), []
        )


def conflicts(*pairs, checked=None, with_main=(), unread=None):
    """find_conflicts()'s answer: each pair (first, later, files), the first in the merge queue."""
    made = [
        queue_status.Conflict(pr(first, auto_merge=True), pr(later), "it is in the merge queue", tuple(files))
        for first, later, files in pairs
    ]
    numbers = sorted({number for first, later, _ in pairs for number in (first, later)})
    return {
        "pairs": None if unread else made,
        "with_main": None if unread else list(with_main),
        "checked": [] if unread else (numbers if checked is None else checked),
        "unread": unread,
    }


class ConflictCommentTests(unittest.TestCase):
    def body(self, found, number):
        return queue_status.comment_body(
            pr(number), [pair for pair in found["pairs"] if pair.later["number"] == number]
        )

    def test_the_later_pull_request_gets_one_comment_naming_the_earlier_the_files_and_what_to_do(self):
        found = conflicts((391, 402, [MODULATION, ENGINE]))
        [command] = queue_status.comment_commands(found, {}, "o/r")
        self.assertEqual(command[:3], ("api", "repos/o/r/issues/402/comments", "-f"))
        body = command[3][len("body=") :]
        self.assertEqual(body, self.body(found, 402))
        self.assertTrue(body.startswith(queue_status.CONFLICT_MARKER))
        for said in (
            "conflicts with #391**, which lands first: it is in the merge queue",
            f"- `{MODULATION}`",
            f"- `{ENGINE}`",
            'git fetch origin pull/402/head && git worktree add --detach "${TMPDIR:-/tmp}/pr-402-trial" FETCH_HEAD',
            "git fetch origin pull/391/head && git -c rerere.enabled=true merge FETCH_HEAD",
            "Once #391 lands, run `git -c rerere.enabled=true merge origin/main`",
            "**Or wait** for #391 to land",
            "deletes it once these pull requests no longer conflict",
        ):
            self.assertIn(said, body)

    def test_the_comment_is_updated_in_place_when_the_conflict_changes_and_left_alone_when_it_hasnt(self):
        found = conflicts((391, 402, [MODULATION, ENGINE]))
        earlier = self.body(conflicts((391, 402, [MODULATION])), 402)
        self.assertEqual(
            queue_status.comment_commands(found, {402: [{"id": 9, "body": earlier}]}, "o/r"),
            [("api", "-X", "PATCH", "repos/o/r/issues/comments/9", "-f", "body=" + self.body(found, 402))],
        )
        same = self.body(found, 402).replace("\n", "\r\n").strip()
        self.assertEqual(queue_status.comment_commands(found, {402: [{"id": 9, "body": same}]}, "o/r"), [])

    def test_the_comment_is_deleted_once_the_pull_requests_no_longer_conflict(self):
        stale: dict[int, list[queue_status.CommentInfo]] = {
            402: [{"id": 9, "body": queue_status.CONFLICT_MARKER + "\nold"}]
        }
        self.assertEqual(
            queue_status.comment_commands(conflicts(checked=[391, 402]), stale, "o/r"),
            [("api", "-X", "DELETE", "repos/o/r/issues/comments/9")],
        )
        found = conflicts((391, 402, [ENGINE]))
        twice: dict[int, list[queue_status.CommentInfo]] = {
            402: [{"id": 9, "body": self.body(found, 402)}, {"id": 10, "body": "duplicate"}]
        }
        self.assertEqual(
            queue_status.comment_commands(found, twice, "o/r"),
            [("api", "-X", "DELETE", "repos/o/r/issues/comments/10")],
        )

    def test_a_pull_request_that_wasnt_checked_keeps_its_comment_and_unread_pairs_change_nothing(self):
        kept: dict[int, list[queue_status.CommentInfo]] = {
            402: [{"id": 9, "body": queue_status.CONFLICT_MARKER + "\nold"}]
        }
        self.assertEqual(queue_status.comment_commands(conflicts(checked=[391], with_main=[402]), kept, "o/r"), [])
        self.assertEqual(queue_status.comment_commands(conflicts(unread="git fetch: no remote"), kept, "o/r"), [])

    def test_a_comment_naming_a_pull_request_that_now_conflicts_with_main_is_kept_as_it_is(self):
        named: dict[int, list[queue_status.CommentInfo]] = {
            402: [{"id": 9, "body": self.body(conflicts((391, 402, [ENGINE])), 402)}]
        }
        self.assertEqual(queue_status.comment_commands(conflicts(checked=[402], with_main=[391]), named, "o/r"), [])
        self.assertEqual(
            queue_status.comment_commands(conflicts(checked=[402], with_main=[384]), named, "o/r"),
            [("api", "-X", "DELETE", "repos/o/r/issues/comments/9")],
        )

    def test_several_earlier_pull_requests_share_one_comment(self):
        found = conflicts((391, 402, [MODULATION]), (399, 402, [ENGINE]))
        [command] = queue_status.comment_commands(found, {}, "o/r")
        body = command[3]
        self.assertIn("conflicts with #391**", body)
        self.assertIn("conflicts with #399**", body)
        self.assertIn("git fetch origin pull/399/head", body)
        self.assertIn("Once #391 and #399 land", body)

    def test_keeping_the_comments_reads_the_checked_pull_requests_and_a_dry_run_changes_nothing(self):
        found, calls = conflicts((391, 402, [MODULATION, ENGINE])), []

        def gh(*args):
            calls.append(args)
            if args[1] == "repos/o/r/issues/402/comments":
                return json.dumps({"id": 9, "body": queue_status.CONFLICT_MARKER + "\nold"}) + "\n"
            return ""

        printed = io.StringIO()
        with contextlib.redirect_stdout(printed):
            self.assertTrue(queue_status.keep_conflict_comments(found, "o/r", dry_run=True, run=gh))
        self.assertEqual(
            [call[1] for call in calls], ["repos/o/r/issues/391/comments", "repos/o/r/issues/402/comments"]
        )
        self.assertIn(f'select(.body | startswith("{queue_status.CONFLICT_MARKER}"))', calls[0][4])
        self.assertTrue(printed.getvalue().startswith("Would run: gh api -X PATCH repos/o/r/issues/comments/9"))
        calls.clear()
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertTrue(queue_status.keep_conflict_comments(found, "o/r", dry_run=False, run=gh))
        self.assertEqual(calls[-1][:4], ("api", "-X", "PATCH", "repos/o/r/issues/comments/9"))

    def test_unread_pairs_or_a_gh_failure_are_reported(self):
        said = io.StringIO()

        def unused(*args: str) -> str:
            raise AssertionError(f"unexpected gh call: {args}")

        with contextlib.redirect_stderr(said):
            self.assertFalse(
                queue_status.keep_conflict_comments(
                    conflicts(unread="git fetch: no remote"), "o/r", dry_run=False, run=unused
                )
            )

            def refused(*args):
                raise queue_status.GhError("gh api: HTTP 403")

            self.assertFalse(
                queue_status.keep_conflict_comments(conflicts((391, 402, [ENGINE])), "o/r", dry_run=False, run=refused)
            )
        self.assertIn("Couldn't pair the pull requests: git fetch: no remote", said.getvalue())
        self.assertIn("Couldn't keep the conflict comments: gh api: HTTP 403", said.getvalue())


class ConflictScreenTests(unittest.TestCase):
    def test_the_screen_and_the_verdict_line_name_the_pairs_without_changing_the_verdict(self):
        data = snapshot()
        data["conflicts"] = conflicts(
            (391, 402, [MODULATION, ENGINE]), (404, 405, ["queue_status.py"]), with_main=[384]
        )
        verdict = queue_status.assess(data)
        self.assertEqual(verdict.kind, "moving")
        lines = queue_status.screen(data, verdict)
        self.assertIn(f"  #402 PR 402: after #391 (it is in the merge queue), in {MODULATION}, {ENGINE}", lines)
        self.assertIn("Conflicting with main (merge origin/main first): #384", lines)
        self.assertRegex(
            lines[-1],
            r"^Verdict: moving: .+\. Next: .+\. Conflicts: #402 takes in #391 \(2 files\); "
            r"#405 takes in #404 \(1 file\)\. .+\.$",
        )
        self.assertNotIn("Conflicts", queue_status.verdict_line(verdict))

    def test_no_pairs_or_unread_pairs_are_said_on_the_screen(self):
        data = snapshot()
        data["conflicts"] = conflicts(checked=[391, 402])
        self.assertIn(
            "Conflicts between pull requests: none among 2 merged onto main",
            queue_status.screen(data, queue_status.assess(data)),
        )
        data["conflicts"] = conflicts(unread="git fetch: not a git repository")
        lines = queue_status.screen(data, queue_status.assess(data))
        self.assertIn("Conflicts between pull requests: unread (git fetch: not a git repository)", lines)
        self.assertNotIn("Conflicts:", lines[-1])

    def test_json_is_all_that_goes_to_standard_output(self):
        data = snapshot(main_runs=[build(9, created=180)], main_sha="f" * 40)
        found = conflicts((391, 402, [MODULATION]))

        def comment(found_, repo, dry_run):
            print("Would run: gh api repos/o/r/issues/402/comments")
            return True

        out, err = io.StringIO(), io.StringIO()
        with (
            mock.patch.object(queue_status, "repository", return_value="o/r"),
            mock.patch.object(queue_status, "read", return_value=data),
            mock.patch.object(queue_status, "actions_status", return_value="operational"),
            mock.patch.object(queue_status, "find_conflicts", return_value=found),
            mock.patch.object(queue_status, "keep_conflict_comments", side_effect=comment),
            mock.patch.dict(os.environ, {"GITHUB_STEP_SUMMARY": ""}),
            contextlib.redirect_stdout(out),
            contextlib.redirect_stderr(err),
        ):
            code = queue_status.main(["--json", "--build-main", "--comment-conflicts", "--dry-run"])
        self.assertEqual(code, 0)
        self.assertEqual(json.loads(out.getvalue())["conflicts"][0]["later"], 402)
        self.assertIn("Would run: gh workflow run native.yml", err.getvalue())
        self.assertIn("Would run: gh api repos/o/r/issues/402/comments", err.getvalue())

    def test_the_json_report_carries_the_verdict_and_the_pairs(self):
        data = snapshot()
        data["conflicts"] = conflicts((391, 402, [MODULATION]), with_main=[384])
        verdict = queue_status.assess(data)
        lines = queue_status.screen(data, verdict)
        report = json.loads(json.dumps(queue_status.report(data, verdict, lines)))
        self.assertEqual(report["verdict"]["kind"], "moving")
        self.assertEqual(report["exit"], 0)
        self.assertEqual(
            report["conflicts"],
            [{"first": 391, "later": 402, "why": "it is in the merge queue", "files": [MODULATION]}],
        )
        self.assertEqual((report["conflicting_with_main"], report["conflicts_unread"]), ([384], None))
        self.assertEqual(report["screen"], lines)

    def test_gh_git_and_actions_status_handle_failures_and_timeouts(self):
        with (
            mock.patch.object(subprocess, "run", side_effect=subprocess.TimeoutExpired(["gh"], 1)),
            self.assertRaisesRegex(queue_status.GhError, "timed out"),
        ):
            queue_status.gh("api", "test")

        failed_gh = subprocess.CompletedProcess(["gh"], 1, stdout="", stderr="bad gateway\n")
        with (
            mock.patch.object(subprocess, "run", return_value=failed_gh),
            self.assertRaisesRegex(queue_status.GhError, "bad gateway"),
        ):
            queue_status.gh("api", "test")

        with (
            mock.patch.object(subprocess, "run", side_effect=subprocess.TimeoutExpired(["git"], 1)),
            self.assertRaisesRegex(queue_status.GitError, "timed out"),
        ):
            queue_status.git("fetch")

        failed_git = subprocess.CompletedProcess(["git"], 128, stdout="", stderr="fatal: error\n")
        with (
            mock.patch.object(subprocess, "run", return_value=failed_git),
            self.assertRaisesRegex(queue_status.GitError, "fatal: error"),
        ):
            queue_status.git("fetch")

        with mock.patch.object(queue_status.urllib.request, "urlopen", side_effect=OSError("offline")):
            self.assertIsNone(queue_status.actions_status())

        unmergeable = snapshot(queue=[entry(405, state="UNMERGEABLE")])
        verdict = queue_status.assess(unmergeable)
        self.assertEqual(verdict.kind, "failing")
        self.assertIn("#405 in the queue is unmergeable", verdict.reason)


if __name__ == "__main__":
    unittest.main()
