---
name: hba-formal-verification
description: Model a demonstrated Human Being Audio ordering, retry, ownership or state-machine failure, reproduce its counterexample and check the implementation in CI. Use when event order matters and a single example misses plausible schedules.
---

# Check a protocol against its history

Work from the HBA root and read the applicable AGENTS.md. Start with the actual failing revision, fixing diff and any relevant review thread. Identify the observable violation and the smallest sequence that can cause it. If one value or boundary causes the defect, prefer a type or a direct regression test. If the history is missing, label a hypothetical trace as such.

## Build the model

- Define the initial state, actors, permitted events, guards and atomic steps. Separate what the implementation sees from what the specification remembers. Derive the expected result from the contract independently of the code being checked.
- State a safety property over every reachable state. For progress, specify fairness or a bounded deadline and check it explicitly. Record bounds on actors, values, steps and time. Include cancellation, reset, duplicate delivery or completion after timeout when the protocol permits them.
- Use the simplest deterministic checker that can cover those choices. For finite cases, enumerate enabled transitions breadth first, retaining the shortest trace per complete state. Include pending work and observer state in the key. Check every reachable prefix, including the last depth. Assert the important situations are reached, including both sides of a decision. For a larger model, pin the tool and fail on timeout, truncation or a missing property.
- Drive real code at the boundary. Compare a pure decision function to the model, or replay model traces through a processor, host or isolated service harness. Keep the binding in CI so a future implementation change can fail it. A model that runs alone only checks the specification.

For audio/message handoffs, split a read from a later write when another thread can intervene. In HBA's MIDI learn fix `7e2941962`, a new controller value could arrive between reading the old value and telling the host. Test that the newer value survives and the host hears the change. A sequentially consistent schedule cannot establish weak-memory correctness, real-time safety or audio quality. Keep the native checks in AGENTS.md.

For retries, distinguish failure before a write from a lost acknowledgement after it. Count durable effects by identity. Use disposable state and simulated vendor failures. See the interruption cases in `factory/release/test_publish.py`.

## Prove the check

Run the same property on the broken revision, fix and candidate. Require the historical violation, then a clean pass. Report the minimal trace, revisions, bounds, exclusions, elapsed time and CI job. Keep historical checkout work local. CI should run the current implementation with deterministic inputs, with no history or live service dependency. Verify discovery and job selection on relevant file changes, including the merge queue.

### Worked example from Queue watch

Read `factory/release/test_queue_model.py` alongside `factory/release/queue_status.py`. A waiting PR gets an hour without a merge. Independent stopwatches start on entry and reset on merge. The implementation receives timestamps only. The model explores up to six events, two waiting PRs, joins, departures, head merges and waits of 1, 59 or 60 minutes. It assumes readable data and no higher-priority failures.

Run this from the HBA root in a checkout containing the skills. The [replay helper](scripts/replay.py) copies one current unittest and its named sibling fixtures into fresh temporary directories. It executes the selected Python source at each revision, so inspect both revisions first. The directories isolate files, not permissions. Use only trusted, offline tests.

```sh
python3 .claude/skills/hba-formal-verification/scripts/replay.py \
  factory/release/queue_status.py \
  test_queue_model.QueueModelTests.test_stall_requires_a_pr_to_wait_an_hour_without_progress \
  536696f10 d76593683 --fixture test_queue_status --failure 'wait 60 min → join'
```

The parent reports a stall immediately on arrival. The fix and working copy must report movement. For another self-contained factory module, change the source, dotted method, two revisions, fixtures and expected failure. Check the test imports the selected module. Use a disposable worktree for multi-file fixes. The release suite runs through `python3 -m unittest discover -s factory/release` in Studio's Python and factory jobs. Keep a new model in its owning suite.
