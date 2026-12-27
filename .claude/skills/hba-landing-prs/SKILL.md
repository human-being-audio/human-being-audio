---
name: hba-landing-prs
description: Land a Human Being Audio pull request on main through the merge queue — its title, body and labels, what to check before auto-merge, watching the queue with `factory/release/queue_status.py`, and what to do when the queue puts a PR out, a PR ahead of yours lands with a conflict, a check fails, main goes red or nothing has merged for an hour; then closing its tickets and cleaning up. Use it whenever opening, queueing, fixing or watching a PR on this repo, reading a failed check's log, waiting for another agent's PR, briefing an agent whose work ends in a PR, when a merge-queue issue or alarm appears, or when a queued branch must take in main.
---

# Landing a PR on main

Work counts when it is on main. Many agents on two machines share one merge queue into main, and the founder
measures progress by merged work. Their alarm is an hour with no merge. A PR is its author's until it is on main
(`AGENTS.md`), so its author fixes what puts it out and sees it through. Decide and act on queue problems, and tell
the founder in a line what happened and what you did.

An ordinary PR needs no go-ahead at any point: finished, checked work is opened and queued in the same turn. The
founder's yes is for a PR labelled `duet` or `owner-decision`, or work they asked to see first, and once given it
lasts until the PR is on main: requeue it as often as the queue puts it out.

**Work that waits for another agent's PR** is yours to time. Watch that PR's state in the background, and take main in
and carry on when it lands. The founder is never the messenger between two agents.

**A brief for an agent whose work ends in a PR** gives the whole trip: open it, queue it, see it to main, close the
ticket. Name the founder only for a decision that is theirs.

## Opening it

- Branch from current `origin/main` in your own worktree. The main checkout is usually building someone's plug-in.
- **Title**: `HBA-NNN: <what is now true, in plain words>`, or several tickets as `HBA-230, HBA-232: …`.
- **Body**, in this order:
  1. what the player sees, with anything removed or moved said first;
  2. per ticket, what changed, with the measured numbers;
  3. the checks and counts by platform, distinguishing the Mac, Windows and Ubuntu machines from CI
  4. what remains untested.

  The body carries no attribution lines.
- **Labels**:
  - the machine: `m4 studio` (`sysctl -n hw.model` reads Mac16,9) or `m1 laptop` (MacBookPro18,1);
  - the session's model: `opus`, `fable`, `neon` or `astra`. If the model has no label yet, make one in the same
    style;
  - `duet` when the founder reviews it before it merges;
  - `owner-decision` when it needs their call.

  Queue a `duet` or `owner-decision` PR only once the founder says so in the conversation.

## Before auto-merge

1. Fetch main and run main's copy of the queue script, since a stale branch's copy misreads builds:

   ```bash
   git show origin/main:factory/release/queue_status.py > "$TMPDIR/queue_status.py"
   GH_REPO=human-being-audio/human-being-audio python3 "$TMPDIR/queue_status.py"
   ```

   Outside the repo it cannot find `studio.json`, so `GH_REPO` names the repository. Its last line is the verdict
   and the next action: do what it says. When the verdict is `moving`, that is to merge `origin/main` into the
   branch, run `python3 factory/quality/ready.py` and build the product. The PR's own run proves the branch only
   against the main it started from.
2. Look for an open `Merge queue: main is red` issue (`gh issue list --search "Merge queue"`). A red main with no
   fix PR open is yours to fix before anything else queues.
3. If a PR ahead of yours in the queue changes shared code or repo rules, test against it too.
4. Ordinary PRs run the Linux checks. A C++ change also builds on Windows, but runs no tests or validators there: the
   changed products, a sample of the rest for shared code, Livecut Redux and the modules. The queue uses main's plan,
   including full sweeps and lint on the selected products, less the Linux lanes your PR's own run just passed on the
   same tree. Shared changes can select every product on Linux, Windows and macOS.
   For JUCE-side or module code, syntax-check with clang 22 first (the
   `hba-shared-platform` skill has the command), and build what the change touches on Windows and Ubuntu while the PR's
   checks run (the `hba-side-machines` skill).
5. Enable auto-merge with `gh pr merge <n> --auto`. Pass no strategy flag: the queue squashes. Queue in the order
   PRs were opened. A newer all-product PR does not go in front of an older one that is waiting for runners.

When you queue several PRs, trial-merge them pairwise first with `git merge-tree --write-tree`. Two PRs that edit
neighbouring lines of one file, such as two sub-bullets added at one place in `modules/AGENTS.md`, conflict once the first is
squashed. Stack them (each branch carries the one before it) and queue them one at a time.

Queue watch trial-merges every open PR pairwise on main the same way. On the later of two that conflict (the earlier
is the one in the queue, else the one with auto-merge on, else the older) it keeps a comment naming the earlier PR,
the files and what to do, and deletes it once they merge cleanly. A PR with that comment takes the conflict in
before it queues: resolve it now with rerere in a scratch worktree as the comment says, or wait for the earlier PR.

## Watching

- While a PR of yours is open, keep a watcher armed: each PR's state and queue entry, entries put out, and the
  `Main:` line of `queue_status.py`. Report a merge, a removal from the queue or a red main in the same turn you see
  it, with its cause and your fix.
- When nothing has merged for an hour, read the runner lines before suspecting the PR. Jobs often wait for macOS
  runners behind main's own build; run `python3 factory/quality/ci_health.py` for current macOS queue waits and lane
  timings.
- A job that GitHub cancelled for want of a runner (concluded `cancelled`, with an empty runner name) says nothing
  about the change. Re-queue the PR, or run `gh run rerun <id> --failed` on your own run.
- Another agent's run is its owner's. When one must be cancelled, give the founder the one `gh run cancel` command
  in a line and carry on.
- While a build runs, do the next piece of work, such as a branch that needs main merged in, or a ticket's notes.

## When the queue puts it out

Read the failed job's log first. A finished run gives it with `gh run view <run> --log-failed`. While other jobs are
still going that prints nothing, and the job's own log is ready at once:

```bash
gh api --allow-escape-sequences repos/human-being-audio/human-being-audio/actions/jobs/<job>/logs > "$TMPDIR/job.log"
```

`gh run view <run> --json jobs` has the job ids.

- **Pushing a fix**: a queued branch refuses pushes (GH006), so dequeue your own PR first. After the push, wait
  until the PR reports `mergeable` with the new head before you enable auto-merge again. Leaving the queue turns
  auto-merge off. Then check that the new queue entry's head commit holds the fix.
- **A conflict with a PR that landed ahead of yours**: resolve it before that PR lands, so the resolution is tested
  in advance.
  1. While the other PR is still in the queue, merge its head into a scratch worktree of your branch. Resolve the
     conflict, build and test the products it touches, and keep the result as a commit (the trial).
  2. When the other PR lands, check whether main is exactly what you tested against:
     `git diff --quiet <its head> origin/main`. It is not when another PR landed in between, or when the queue
     had to merge main into it.
  3. Merge `origin/main` into your branch, and take the resolved files from the trial:
     `git checkout <trial> -- <files>`.
  4. If step 2 held, confirm `git diff --quiet <trial> HEAD`: the checks you ran on the trial hold for this tree.
     If it did not, the trial's resolution is a starting point, not a proof: build and test the products the
     conflict touches again. Then push and enable auto-merge again.

## After it lands

- Main gets one squashed commit, so your branch's own commits never reach it, and
  `git merge-base --is-ancestor <branch> origin/main` answers no even for a landed branch. Check the PR's state
  instead (`gh pr view <n> --json state,mergeCommit`). For an agent branch folded into a larger PR, check that its
  head is in that PR's branch.
- On each ticket, comment what landed with the measured numbers, and mark it Done. Close the project with its last
  ticket.
- Remove the worktrees and build folders the work made. The `hba-shared-platform` skill covers worktrees that the
  harness locked for agents.
