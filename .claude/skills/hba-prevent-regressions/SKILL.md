---
name: hba-prevent-regressions
description: Mine Human Being Audio fixes and PR reviews for recurring mistakes, choose the strongest practical enforcement and prove it against history. Use for a prevention pass, a repeated correction or a request to make a class of defects impossible.
---

# Prevent a repeat

Work from the HBA root. Read AGENTS.md and the instructions nearest the requested area. Respect a review-only request. For an open-ended pass, start with one subsystem and rank failures by observed recurrence, harm, reach across products and the cost of enforcing the rule.

## Find evidence

1. Trace the owner and its tests with `git log --oneline -- <paths>`, `git log -G '<changed expression>' -p -- <paths>` and `git show <fix> -- <paths>`. Follow renames or moved helpers. Check related products for independent copies. Count distinct failures, excluding duplicate reports of the same event.
2. Read the associated PR's inline threads, reviews and discussion using GitHub. A CLI fallback is `gh api --paginate repos/{owner}/{repo}/pulls/<number>/comments`, plus the corresponding pull reviews and issue comments. Ignore deployment chatter. Check the reviewed SHA against the merged diff and today's code. If reviews are unavailable, record that gap.
3. Write down the trigger, observable harm, invariant, existing protection and remaining hole. A review is a lead. For example, [Prism Vein's sparse chord review](https://github.com/human-being-audio/human-being-audio/pull/633#discussion_r4990426582) concerns gain after releasing one of two strings. Inspect `products/prism-vein/core/include/pv/chords.h` and the survivor cases in `products/prism-vein/tests/EngineTests.cpp` before proposing another fix.
4. Separate already prevented, confirmed open and unverified cases. If the owner and checks already cover it, demonstrate that and move on. Keep findings in the response, ticket or PR.

## Choose the earliest effective constraint

- **Architecture.** Remove a second writer or source of truth. Consult `.claude/skills/hba-shared-platform/SKILL.md` before inventing a shared layer. Check saved bytes, automation order and audible output where relevant.
- **Types.** Narrow construction, encode legal states or derive constants and assert relationships at compile time. Preserve real-time constraints and serialized values.
- **Lint.** For a mechanically recognizable violation, extend `factory/quality/repo_rules.py` and `factory/quality/test_repo_rules.py`. Include a real offending fixture and a nearby legal case. Name the location, consequence and replacement. Reuse scanners and keep the plan job cheap.
- **Behavior.** If the constraint depends on runtime inputs, exercise the public boundary. For ordering failures use `hba-formal-verification`. For brittle existing checks use `hba-test-contracts`. For promises in prose use `hba-no-comments`.

Explain why the chosen layer fits. Combine layers only when they cover different failure modes. Preserve every security, privacy, licensing and legal check.

## Prove and deliver one step

Keep the checker and inputs fixed. Use a temporary directory or separate worktree to run it on the last bad source, the fix and the candidate. For a type change, replay the rejected construction. For an architectural change, try the former bypass and exercise the supported path. Match the intended failure. A missing dependency, unrelated build error or zero selected tests proves nothing. Label a synthetic mutation separately if the historical case cannot be replayed.

For a file-based rule, pass the historical file as data to the current matcher. For example, `wrapping_millisecond_counter_hits` in `factory/quality/repo_rules.py` accepts a list of paths and a scratch root. Put `git show 724607ba9^:products/bench/plugin/src/PluginModel.cpp` under that root at the same relative path. It should flag line 53. Repeat with `724607ba9` and today's file and expect no hits. This checks the matcher without running old code.

Run the owning suites from AGENTS.md. Repo rules inspect tracked paths. Include new files in the worktree index when appropriate. Leave `GIT_INDEX_FILE` unset for the suites because their fixtures create separate Git repositories. Confirm CI selects the check for changes to the owner. Give the revisions or review URL, exact command, before/after result, legitimate control case, remaining limits and untested platforms.

Group one invariant, its enforcement and its proof in each independently verifiable PR. When authorized to publish, follow `.claude/skills/hba-landing-prs/SKILL.md`. Otherwise leave a reviewable local change. Never infer permission to publish from this skill.
