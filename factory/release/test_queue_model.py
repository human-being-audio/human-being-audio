"""Compare Queue watch with a stopwatch per waiting PR over bounded queue histories."""

from __future__ import annotations

import unittest
from collections import deque
from typing import NamedTuple

from test_queue_status import entry, snapshot

import queue_status


class Queue(NamedTuple):
    since_merge: int = 0
    ages: tuple[int, ...] = ()
    watches: tuple[int, ...] = ()

    def steps(self):
        for minutes in (1, 59, 60):
            yield (
                f"wait {minutes} min",
                Queue(
                    self.since_merge + minutes,
                    tuple(age + minutes for age in self.ages),
                    tuple(watch + minutes for watch in self.watches),
                ),
            )
        if len(self.ages) < 2:
            yield "join", Queue(self.since_merge, (*self.ages, 0), (*self.watches, 0))
        if self.ages:
            yield "merge head", Queue(0, self.ages[1:], (0,) * (len(self.ages) - 1))
            for i in range(len(self.ages)):
                yield (
                    f"leave slot {i + 1}",
                    Queue(
                        self.since_merge, self.ages[:i] + self.ages[i + 1 :], self.watches[:i] + self.watches[i + 1 :]
                    ),
                )


class QueueModelTests(unittest.TestCase):
    def test_stall_requires_a_pr_to_wait_an_hour_without_progress(self):
        pending: deque[tuple[Queue, tuple[str, ...]]] = deque([(Queue(), ())])
        seen = {Queue()}
        outcomes = set()
        while pending:
            state, trace = pending.popleft()
            waiting = [entry(i, position=i, enqueued=age) for i, age in enumerate(state.ages, 1)]
            actual = queue_status.assess(snapshot(queue=waiting, last_merge=state.since_merge)).kind
            expected = "stalled" if any(watch >= 60 for watch in state.watches) else "moving"
            outcomes.add(expected)
            self.assertEqual(
                actual,
                expected,
                f"After {' → '.join(trace) or 'initial merge'} ({state}), count only time each PR waited "
                "without a merge. Reset every remaining PR's clock on merge.",
            )
            if len(trace) == 6:
                continue
            for action, successor in state.steps():
                if successor not in seen:
                    seen.add(successor)
                    pending.append((successor, (*trace, action)))
        self.assertIn(Queue(60, (0,), (0,)), seen, "Exercise a fresh arrival after an idle hour")
        self.assertIn(Queue(0, (60,), (0,)), seen, "Exercise progress with an older PR still waiting")
        self.assertEqual(outcomes, {"moving", "stalled"})
