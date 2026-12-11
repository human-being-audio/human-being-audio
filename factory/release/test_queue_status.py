"""queue_status.py's verdict and issue over plain data, and its gh layer over recorded answers: no network."""
import contextlib
import datetime
import io
import json
import unittest

import queue_status

NOW = datetime.datetime(2026, 12, 7, 5, 0, tzinfo=datetime.timezone.utc)


def at(minutes_ago):
    return (NOW - datetime.timedelta(minutes=minutes_ago)).strftime("%Y-%m-%dT%H:%M:%SZ")


def entry(number, position=1, state="AWAITING_CHECKS", enqueued=30):
    return {"position": position, "state": state, "number": number, "title": f"PR {number}", "enqueued": at(enqueued)}


def run(run_id, number=None, event="merge_group", status="in_progress", conclusion="", created=20, branch=None):
    branch = branch or f"gh-readonly-queue/main/pr-{number}-{run_id:040x}"
    return {"id": run_id, "event": event, "status": status, "conclusion": conclusion, "branch": branch,
            "created": at(created)}


def job(name, status="completed", conclusion="success", label="ubuntu-26.04", runner="GitHub Actions 7"):
    return {"name": name, "status": status, "conclusion": conclusion, "labels": [label], "runner": runner}


def unstarted(name, label="macos-26"):
    return job(name, conclusion="cancelled", label=label, runner="")


def pr(number, auto_merge=False, draft=False):
    return {"number": number, "title": f"PR {number}", "branch": f"agent/pr-{number}", "draft": draft,
            "auto_merge": auto_merge}


def build(run_id, conclusion="success", status="completed", created=30, sha="c30858c9f27f", title="Web: press page"):
    return {"id": run_id, "event": "schedule", "status": status, "conclusion": conclusion, "branch": "main",
            "created": at(created), "sha": sha, "title": title}


def snapshot(queue=(), last_merge=10, queue_runs=(), active_runs=(), open_prs=(), jobs=None, unread=(),
             main_runs=(), main_sha=None, actions="operational"):
    return {"now": NOW, "last_merge": None if last_merge is None else NOW - datetime.timedelta(minutes=last_merge),
            "queue": None if queue is None else list(queue),
            "queue_runs": None if queue_runs is None else list(queue_runs),
            "active_runs": None if active_runs is None else list(active_runs),
            "open_prs": None if open_prs is None else list(open_prs), "jobs": dict(jobs or {}),
            "main_runs": None if main_runs is None else list(main_runs), "main_sha": main_sha,
            "actions": actions, "unread": list(unread)}


class VerdictTests(unittest.TestCase):
    def test_an_empty_queue_is_moving(self):
        self.assertEqual(queue_status.assess(snapshot(last_merge=600)).kind, "moving")

    def test_a_queue_building_on_its_own_runners_is_moving(self):
        mine = run(1, 270)
        verdict = queue_status.assess(snapshot(
            queue=[entry(270)], queue_runs=[mine], active_runs=[mine],
            jobs={1: [job("plan"), job("tract-form · macOS", "in_progress", None, "macos-26"),
                      job("cutline · macOS", "queued", None, "macos-26")]}))
        self.assertEqual(verdict.kind, "moving")
        self.assertEqual(queue_status.EXIT[verdict.kind], 0)

    def test_pull_request_runs_holding_the_macos_runners_the_queue_waits_for(self):
        mine, theirs = run(1, 270), run(2, event="pull_request", branch="agent/everything")
        verdict = queue_status.assess(snapshot(
            queue=[entry(270)], queue_runs=[mine], active_runs=[mine, theirs],
            jobs={1: [job("cutline · macOS", "queued", None, "macos-26")],
                  2: [job("valence · macOS", "in_progress", None, "macos-26")]}))
        self.assertEqual(verdict.kind, "waiting on runners")
        self.assertIn("agent/everything", verdict.reason)
        self.assertEqual(queue_status.EXIT[verdict.kind], 0)

    def test_a_pull_request_run_on_a_platform_the_queue_doesnt_wait_for_isnt_in_the_way(self):
        mine, theirs = run(1, 270), run(2, event="pull_request", branch="agent/linux")
        verdict = queue_status.assess(snapshot(
            queue=[entry(270)], queue_runs=[mine], active_runs=[mine, theirs],
            jobs={1: [job("cutline · macOS", "queued", None, "macos-26")],
                  2: [job("cutline · Ubuntu x64", "in_progress", None)]}))
        self.assertEqual(verdict.kind, "moving")

    def test_an_hour_without_a_merge_with_the_queue_waiting_is_stalled(self):
        mine = run(1, 270)
        stalled = queue_status.assess(snapshot(queue=[entry(270)], last_merge=60, queue_runs=[mine],
                                               active_runs=[mine], jobs={1: []}))
        self.assertEqual(stalled.kind, "stalled")
        self.assertIn("since 2026-12-07 04:00 UTC", stalled.reason)
        self.assertEqual(queue_status.EXIT[stalled.kind], 1)
        not_yet = queue_status.assess(snapshot(queue=[entry(270)], last_merge=59, queue_runs=[mine],
                                               active_runs=[mine], jobs={1: []}))
        self.assertEqual(not_yet.kind, "moving")

    def test_an_empty_queue_never_stalls(self):
        self.assertEqual(queue_status.assess(snapshot(last_merge=24 * 60)).kind, "moving")

    def test_a_stall_names_the_pull_request_runs_holding_runners_the_queue_needs(self):
        mine, theirs = run(1, 270), run(2, event="pull_request", branch="agent/everything")
        verdict = queue_status.assess(snapshot(
            queue=[entry(270)], last_merge=75, queue_runs=[mine], active_runs=[mine, theirs],
            jobs={1: [job("cutline · macOS", "queued", None, "macos-26")],
                  2: [job("valence · macOS", "in_progress", None, "macos-26")]}))
        self.assertEqual(verdict.kind, "stalled")
        self.assertIn("agent/everything", verdict.action)

    def test_a_failed_job_in_a_queue_entrys_run_is_failing_and_named(self):
        mine = run(1, 270, status="in_progress")
        verdict = queue_status.assess(snapshot(
            queue=[entry(270)], queue_runs=[mine], active_runs=[mine],
            jobs={1: [job("plan"), job("Studio PR checks", conclusion="failure"),
                      job("datum · Ubuntu x64", conclusion="failure")]}))
        self.assertEqual(verdict.kind, "failing")
        self.assertIn("#270", verdict.reason)
        self.assertIn("failed at datum · Ubuntu x64", verdict.reason)
        self.assertEqual(queue_status.EXIT[verdict.kind], 1)

    def test_an_entrys_run_from_before_it_was_queued_is_an_earlier_attempt(self):
        earlier = run(1, 270, status="completed", conclusion="failure", created=90)
        verdict = queue_status.assess(snapshot(queue=[entry(270, enqueued=5)], queue_runs=[earlier],
                                               jobs={1: [job("plan", conclusion="failure")]}))
        self.assertEqual(verdict.kind, "moving")

    def test_a_failure_while_stalled_says_both(self):
        mine = run(1, 270, status="completed", conclusion="failure")
        verdict = queue_status.assess(snapshot(queue=[entry(270)], last_merge=80, queue_runs=[mine],
                                               jobs={1: [job("plan", conclusion="failure")]}))
        self.assertEqual(verdict.kind, "failing")
        self.assertIn("nothing merged to main since", verdict.reason)

    def test_an_ejected_pull_request_is_failing_and_names_its_first_failed_job(self):
        failed = run(1, 268, status="completed", conclusion="failure")
        verdict = queue_status.assess(snapshot(
            queue_runs=[failed], open_prs=[pr(268)],
            jobs={1: [job("plan", conclusion="failure"), job("Studio PR checks", conclusion="failure")]}))
        self.assertEqual(verdict.kind, "failing")
        self.assertIn("#268 was ejected", verdict.reason)
        self.assertIn("failed at plan", verdict.reason)
        self.assertIn("Ejected (open, auto-merge off, newest merge-group run failed):",
                      queue_status.screen(snapshot(queue_runs=[failed], open_prs=[pr(268)],
                                                   jobs={1: [job("plan", conclusion="failure")]}), verdict))

    def test_a_pull_request_is_not_ejected_while_queued_waiting_for_auto_merge_parked_or_passing(self):
        failed = run(1, 268, status="completed", conclusion="failure", created=90)
        for case in (snapshot(queue=[entry(268, enqueued=5)], queue_runs=[failed]),
                     snapshot(queue_runs=[failed], open_prs=[pr(268, auto_merge=True)]),
                     snapshot(queue_runs=[failed], open_prs=[pr(268, draft=True)]),
                     snapshot(queue_runs=[run(1, 268, status="completed", conclusion="cancelled")],
                              open_prs=[pr(268)]),
                     snapshot(queue_runs=[failed, run(2, 268, status="completed", conclusion="success", created=10)],
                              open_prs=[pr(268)])):
            with self.subTest(case=case):
                self.assertEqual(queue_status.assess(case).kind, "moving")

    def test_what_gh_couldnt_read_is_never_moving(self):
        for case in (snapshot(queue=None, unread=["the merge queue (gh api: HTTP 502)"]),
                     snapshot(last_merge=None, unread=["the last merge to main (gh api: HTTP 502)"]),
                     snapshot(active_runs=None, unread=["the running and waiting runs (gh run: timeout)"])):
            with self.subTest(case=case["unread"]):
                verdict = queue_status.assess(case)
                self.assertEqual(verdict.kind, "unreadable")
                self.assertIn("couldn't read", verdict.reason)
                self.assertEqual(queue_status.EXIT[verdict.kind], 2)
                self.assertNotIn("moving", queue_status.screen(case, verdict)[-1])

    def test_main_is_red_when_its_newest_build_failed_and_names_the_commit_and_jobs(self):
        for conclusion in ("failure", "timed_out"):
            with self.subTest(conclusion):
                case = snapshot(main_runs=[build(9, created=90), build(10, conclusion, created=40)],
                                jobs={10: [job("datum · macOS", conclusion=conclusion, label="macos-26"),
                                           job("Studio PR checks", conclusion="failure")]})
                verdict = queue_status.assess(case)
                self.assertEqual(verdict.kind, "main is red")
                self.assertIn("c30858c9 (Web: press page)", verdict.reason)
                self.assertIn("failed at datum · macOS, Studio PR checks", verdict.reason)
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
        starved = [job("plan"), unstarted("macos (cutline) / cutline · macOS plugin"),
                   job("Studio PR checks", conclusion="failure")]
        after_green = snapshot(main_runs=[build(9, created=200), build(10, "failure", created=40)], jobs={10: starved})
        self.assertEqual(queue_status.assess(after_green).kind, "moving")
        self.assertIn("Main: green (newest finished build, c30858c9, passed)",
                      queue_status.screen(after_green, queue_status.assess(after_green)))
        after_red = snapshot(main_runs=[build(9, "failure", created=200, sha="aaaaaaaa1111"),
                                        build(10, "failure", created=40)], jobs={10: starved})
        self.assertIn("aaaaaaaa", queue_status.assess(after_red).reason)
        # A job that failed on a runner is an answer, whatever else found none; a job cancelled after a runner took
        # it (a timeout) still owes one, alone or beside jobs that found none.
        timed_out = job("cutline · macOS", conclusion="cancelled")
        for jobs in (starved + [job("datum · Ubuntu x64", conclusion="failure")], starved + [timed_out],
                     [timed_out, job("Studio PR checks", conclusion="failure")]):
            self.assertEqual(queue_status.assess(snapshot(main_runs=[build(9, created=200),
                                                                     build(10, "failure", created=40)],
                                                          jobs={10: jobs})).kind, "main is red")

    def test_a_queue_entry_put_out_for_want_of_a_runner_is_told_to_queue_again(self):
        gone = run(1, 293, status="completed", conclusion="failure")
        verdict = queue_status.assess(snapshot(
            queue_runs=[gone], open_prs=[pr(293)],
            jobs={1: [unstarted("macos (cutline) / cutline · macOS plugin"),
                      job("Studio PR checks", conclusion="failure")]}))
        self.assertEqual(verdict.kind, "failing")
        self.assertIn("#293 was ejected", verdict.reason)
        self.assertIn("failed at macos (cutline) / cutline · macOS plugin (GitHub cancelled it before any runner "
                      "took it: queue the pull request again)", verdict.reason)

    def test_a_stall_during_a_github_outage_says_so(self):
        mine = run(1, 270)
        case = snapshot(queue=[entry(270)], last_merge=75, queue_runs=[mine], active_runs=[mine], jobs={1: []},
                        actions="major_outage")
        verdict = queue_status.assess(case)
        self.assertEqual(verdict.kind, "stalled")
        self.assertIn("GitHub reports Actions major outage", verdict.action)
        self.assertIn("close and reopen any pull request that got no run", verdict.action)
        self.assertTrue(queue_status.screen(case, verdict)[1].startswith("GitHub Actions: major outage"))
        for fine in ("operational", None):
            calm = snapshot(actions=fine)
            self.assertFalse(any("GitHub Actions" in line for line in queue_status.screen(calm, queue_status.assess(calm))))

    def test_mains_build_is_due_two_hours_after_the_newest_when_its_head_is_unbuilt(self):
        head, old = "f" * 40, "c30858c9f27f"
        due = queue_status.main_build_due
        self.assertTrue(due(snapshot(main_runs=[build(9, created=120, sha=old)], main_sha=head)))
        self.assertFalse(due(snapshot(main_runs=[build(9, created=119, sha=old)], main_sha=head)))
        self.assertFalse(due(snapshot(main_runs=[build(9, created=300, sha=head)], main_sha=head)))
        self.assertFalse(due(snapshot(main_runs=[build(9, "failure", created=300, sha=head)], main_sha=head)))
        # One building or waiting already holds the newest commits; unread, there is nothing to go on.
        self.assertFalse(due(snapshot(main_runs=[build(9, created=300, sha=old),
                                                 build(10, "", "queued", created=200, sha=old)], main_sha=head)))
        self.assertFalse(due(snapshot(main_runs=[build(9, created=300, sha=old)])))
        self.assertFalse(due(snapshot(main_runs=None, main_sha=head)))
        self.assertFalse(due(snapshot(main_runs=[], main_sha=head)))
        self.assertFalse(due(snapshot(main_runs=[build(9, created=300, sha=old)], main_sha=head,
                                      actions="major_outage")))
        # A build of the head that was cancelled, or whose jobs found no runner, hasn't built it.
        self.assertTrue(due(snapshot(main_runs=[build(9, "cancelled", created=150, sha=head)], main_sha=head)))
        self.assertTrue(due(snapshot(
            main_runs=[build(9, "failure", created=150, sha=head)], main_sha=head,
            jobs={9: [unstarted("valence · macOS"), job("Studio PR checks", conclusion="failure")]})))

    def test_mains_build_waits_for_an_empty_queue_up_to_six_hours(self):
        head, old = "f" * 40, "c30858c9f27f"
        due = queue_status.main_build_due
        for queue in ([entry(397)], None):
            self.assertFalse(due(snapshot(queue=queue, main_runs=[build(9, created=359, sha=old)], main_sha=head)))
            self.assertTrue(due(snapshot(queue=queue, main_runs=[build(9, created=360, sha=old)], main_sha=head)))
        self.assertTrue(due(snapshot(queue=[], main_runs=[build(9, created=120, sha=old)], main_sha=head)))

    def test_the_screen_says_when_mains_head_has_no_finished_build(self):
        case = snapshot(main_runs=[build(9, created=200)], main_sha="f" * 40)
        self.assertIn("  main's head ffffffff has no finished build; the newest started 200 minutes ago",
                      queue_status.screen(case, queue_status.assess(case)))
        built = snapshot(main_runs=[build(9, created=200, sha="f" * 40)], main_sha="f" * 40)
        self.assertFalse(any("no finished build" in line for line in queue_status.screen(built, queue_status.assess(built))))

    def test_main_is_red_outranks_a_failing_and_stalled_queue(self):
        failed = run(1, 270, status="completed", conclusion="failure")
        verdict = queue_status.assess(snapshot(queue=[entry(270)], last_merge=90, queue_runs=[failed],
                                               jobs={1: [job("plan", conclusion="failure")]},
                                               main_runs=[build(9, "failure")]))
        self.assertEqual(verdict.kind, "main is red")

    def test_the_screen_ends_with_the_verdict_and_the_next_action(self):
        verdict = queue_status.assess(snapshot())
        self.assertRegex(queue_status.screen(snapshot(), verdict)[-1], r"^Verdict: moving: .+\. Next: .+\.$")


class IssueTests(unittest.TestCase):
    URL = "https://github.test/runs/1"
    STALLED = queue_status.Verdict("stalled", "2 pull requests queued and nothing merged to main since x", "act")

    def test_a_first_alarm_opens_the_issue(self):
        other = {"number": 3, "title": "Store watch: the store needs attention", "body": ""}
        self.assertEqual(queue_status.issue_commands(self.STALLED, [other], self.URL), [
            ("issue", "create", "--title", "Merge queue: stalled", "--body", queue_status.issue_body(self.STALLED))])

    def test_the_same_verdict_notifies_once(self):
        issue = {"number": 7, "title": "Merge queue: stalled", "body": queue_status.issue_body(self.STALLED).strip()}
        self.assertEqual(queue_status.issue_commands(self.STALLED, [issue], self.URL), [])

    def test_a_changed_verdict_updates_the_issue_and_comments(self):
        issue = {"number": 7, "title": "Merge queue: stalled", "body": queue_status.issue_body(self.STALLED)}
        failing = queue_status.Verdict("failing", "#270 in the queue: its merge-group run failed at plan", "fix")
        commands = queue_status.issue_commands(failing, [issue], self.URL)
        self.assertEqual(commands[0], ("issue", "edit", "7", "--title", "Merge queue: failing",
                                       "--body", queue_status.issue_body(failing)))
        self.assertEqual(commands[1][:3], ("issue", "comment", "7"))
        self.assertIn("failed at plan", commands[1][4])
        self.assertIn(self.URL, commands[1][4])

    def test_a_red_main_opens_the_same_single_issue(self):
        red = queue_status.Verdict("main is red", "main's build of c30858c9 (x) failed at plan", "revert")
        self.assertEqual(queue_status.issue_commands(red, [], self.URL)[0][:4],
                         ("issue", "create", "--title", "Merge queue: main is red"))
        issue = {"number": 7, "title": "Merge queue: stalled", "body": queue_status.issue_body(self.STALLED)}
        self.assertEqual([command[:3] for command in queue_status.issue_commands(red, [issue], self.URL)],
                         [("issue", "edit", "7"), ("issue", "comment", "7")])

    def test_moving_again_closes_the_issue_and_waiting_on_runners_does_too(self):
        issue = {"number": 7, "title": "Merge queue: stalled", "body": "old"}
        for kind in ("moving", "waiting on runners"):
            verdict = queue_status.Verdict(kind, "the queue is empty", "nothing to do")
            commands = queue_status.issue_commands(verdict, [issue], self.URL)
            self.assertEqual([command[:3] for command in commands], [("issue", "close", "7")])
            self.assertEqual(queue_status.issue_commands(verdict, [], self.URL), [])

    def test_an_unreadable_queue_leaves_the_issue_as_it_is(self):
        issue = {"number": 7, "title": "Merge queue: stalled", "body": "old"}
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
        self.assertTrue(printed.getvalue().startswith("Would run: gh issue create -R o/r --title 'Merge queue: stalled'"))


class BuildMainTests(unittest.TestCase):
    DUE = dict(main_runs=[build(9, created=180)], main_sha="f" * 40)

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
        self.assertIn("Couldn't start main's build: gh workflow run: HTTP 403", said)


class ReadTests(unittest.TestCase):
    def answers(self, failing=(), merged=(), main_runs=(), jobs=None):
        queue = {"data": {"repository": {"mergeQueue": {"entries": {"nodes": [
            {"position": 1, "state": "AWAITING_CHECKS", "enqueuedAt": at(30),
             "pullRequest": {"number": 270, "title": "PR 270"}}]}}}}}
        merge_runs = [{"databaseId": 1, "event": "merge_group", "status": "in_progress", "conclusion": "",
                       "headBranch": "gh-readonly-queue/main/pr-270-abc", "createdAt": at(20)}]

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
                if "--workflow" in args:
                    return json.dumps(list(main_runs))
                return "[]"
            for run_id, rows in (jobs or {}).items():
                if f"/actions/runs/{run_id}/jobs" in args[1]:
                    return "\n".join(json.dumps(row) for row in rows)
            if args[:2] == ("pr", "list"):
                return "[]"
            if "/actions/runs/1/jobs" in args[1]:
                return "\n".join(json.dumps(j) for j in [
                    {"name": "plan", "status": "completed", "conclusion": "success", "labels": ["ubuntu-26.04"]},
                    {"name": "cutline · macOS", "status": "queued", "conclusion": None, "labels": ["macos-26"]}])
            raise AssertionError(args)

        return gh

    def test_gh_answers_become_the_snapshot(self):
        data = queue_status.read("o/r", NOW, self.answers())
        self.assertEqual(data["unread"], [])
        self.assertEqual(data["last_merge"], NOW - datetime.timedelta(minutes=15))
        self.assertEqual(data["main_sha"], "f00dfeed")
        self.assertEqual([e["number"] for e in data["queue"]], [270])
        self.assertEqual(queue_status.tally(data["jobs"][1]), {"macOS": [0, 1]})
        self.assertEqual(queue_status.assess(data).kind, "moving")

    def test_the_last_merge_is_when_the_pull_request_merged_not_when_the_queue_dated_its_commit(self):
        # The fake dates main's commit 15 minutes ago; its pull request landed 2 minutes ago.
        data = queue_status.read("o/r", NOW, self.answers(merged=[at(2)]))
        self.assertEqual(data["unread"], [])
        self.assertEqual(data["last_merge"], NOW - datetime.timedelta(minutes=2))
        unmerged = queue_status.read("o/r", NOW, self.answers(merged=[None]))
        self.assertEqual(unmerged["last_merge"], NOW - datetime.timedelta(minutes=15))

    def test_a_failed_build_of_main_is_read_until_one_gives_an_answer(self):
        def row(run_id, conclusion, created, sha, event="schedule"):
            return {"databaseId": run_id, "event": event, "status": "completed", "conclusion": conclusion,
                    "headBranch": "main", "createdAt": at(created), "headSha": sha, "displayTitle": "A merge"}

        gate = {"name": "Studio PR checks", "status": "completed", "conclusion": "failure", "labels": ["ubuntu-26.04"],
                "runner": "GitHub Actions 7"}
        starved = [{"name": "valence · macOS", "status": "completed", "conclusion": "cancelled", "labels": ["macos-26"],
                    "runner": ""}, gate]
        broke = [{"name": "datum · Ubuntu x64", "status": "completed", "conclusion": "failure",
                  "labels": ["ubuntu-26.04"], "runner": "GitHub Actions 8"}, gate]
        # A fork's pull request from its own branch "main" is listed among main's builds, and is none of them.
        runs = [row(13, "success", 5, "d" * 40, "pull_request"), row(12, "failure", 40, "c" * 40),
                row(11, "failure", 160, "b" * 40), row(10, "success", 300, "a" * 40)]
        data = queue_status.read("o/r", NOW, self.answers(main_runs=runs, jobs={12: starved, 11: broke}))
        self.assertEqual(data["unread"], [])
        self.assertEqual(sorted(data["jobs"]), [1, 11, 12])
        self.assertEqual([build["id"] for build in data["main_runs"]], [12, 11, 10])
        verdict = queue_status.assess(data)
        self.assertEqual(verdict.kind, "main is red")
        self.assertIn("bbbbbbbb", verdict.reason)
        self.assertIn("failed at datum · Ubuntu x64, Studio PR checks", verdict.reason)

    def test_a_gh_failure_is_named_and_the_verdict_is_unreadable(self):
        data = queue_status.read("o/r", NOW, self.answers(failing={"api graphql"}))
        self.assertIsNone(data["queue"])
        self.assertIn("the merge queue (gh api graphql: HTTP 502)", data["unread"])
        self.assertEqual(queue_status.assess(data).kind, "unreadable")


if __name__ == "__main__":
    unittest.main()
