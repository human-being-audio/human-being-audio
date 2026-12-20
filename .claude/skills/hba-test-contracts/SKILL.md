---
name: hba-test-contracts
description: Audit and safely replace implementation-coupled Human Being Audio tests with observable contract checks, real integrations or model replays while preserving security and legal coverage. Use for test refactors and proposed test deletions.
---

# Replace a brittle assertion without losing a guarantee

Read the applicable HBA AGENTS.md files. Trace each candidate to its introducing change, reviews and current callers. For each assertion, identify the defect it detects, the observable contract, its new location and the evidence of equal or stronger protection.

**Keep every test guarding security, privacy, authorization, integrity, licensing, notices, entitlements or other legal obligations.** Preserve the original checks in mixed tests too. When uncertain, retain the test. Keep useful unit tests for DSP identities, numeric edge cases and hard real-time constraints. Saved bytes, public parameter order, callback thread and externally visible event order can be contracts.

A test is suspect when a harmless change of private representation, helper names or internal call order breaks it. Try such a refactor in scratch. Also try the actual historical defect. A replacement should tolerate the former and catch the latter.

## Choose the nearest real boundary

- **Audio and host.** Feed MIDI or audio through the processor. Observe output, latency, recall, automation or gestures. Vary block boundaries and rates when meaningful. Use `modules/plugin-host/tests/UndoTests.cpp` for shared edit semantics and `factory/release/fixtures` for earlier sessions. Derive tolerances from the signal or contract. Preserve allocation and RealtimeSanitizer probes.
- **Editor.** Play the gesture, cancellation and reopen path through the product's UI scripts. Check focus, resulting parameter and balanced host gestures. Keep image checks for visual claims. Report actual host and device coverage.
- **Release and web.** Use real disposable files, archives, processes or route handlers. When persistence uses a database, run the actual adapter and migrations against an isolated test instance with teardown. For replay and idempotency verify durable results across attempts. Keep vendor requests offline using supported test services. Follow `web/AGENTS.md` for Effect layers and the test clock. Never publish, charge or send mail for a test.
- **Ordering.** Use `hba-formal-verification` for a demonstrated protocol bug and bind its traces to the real boundary. A model alone cannot replace integration coverage.

For example, in `factory/release/test_publish.py` a request count may protect against duplicate delivery, and a check on attestations may carry security meaning. Inspect the guarantees first. Verify the final stored files and beneficiaries after interruption even when a retry changes the request sequence.

## Gate removal

Run old and new checks side by side before removing anything. Replay each protected failure against the replacement and verify a known-good case. Confirm the same platforms, CI selection, suite depth and failure diagnostics remain covered. Retain any test with a unique or unproven guarantee. For each removal, give the old test, replacement, reproduced failure, passing command and remaining limits in the same reviewable change. An audit request alone authorizes no deletion.
