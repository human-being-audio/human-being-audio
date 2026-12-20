---
name: hba-no-comments
description: Remove narration and replace fragile comment promises with enforced constraints in Human Being Audio code. Use for scoped comment audits, no-comments requests and stale instructions embedded in source.
---

# Make the constraint survive the comment

Read the HBA root and local AGENTS.md. Stay within the requested paths or diff. Read the surrounding code, callers and relevant fixes before deleting anything. Use `git blame -L <start>,<end> -- <file>` when the reason has been lost.

For a first pass over tracked native and factory sources, substitute the desired repository-relative prefix below. `factory/quality/repo_rules.py` defines the supported languages and scope. Inspect other files, including web code and new files, separately.

```sh
PYTHONPATH=factory/quality python3 - modules/plugin-host/ <<'PY'
import sys
import repo_rules as rules

paths = [p for p in rules.tracked_files() if p.startswith(tuple(sys.argv[1:]))]
for path, line, text in rules.scan_comments(paths):
    if any(check(text) for check in (rules.history_number, rules.work_marker, rules.sync_promise)):
        print(f"{path}:{line} {text.strip()}")
PY
```

The scan catches a few known patterns. Review the rest by meaning.

- Delete narration, obsolete history and redundant headings when the code already says it. Improve a misleading name locally if that removes ambiguity.
- For a promise, first identify what breaks when it is violated. Derive both values from one owner, encode the restriction in a type, add a precise lint naming the fix, or exercise the observable behavior. Prove the check on the old failure or a clearly labelled deliberate violation before deleting the promise. If no safe enforcement fits, keep the rationale and say what remains.
- Keep essential why, including units or conventions the API cannot express, real-time ownership, host quirks and mathematical assumptions. Verify claims against the implementation. A stale API name can coexist with a valid reason.
- Preserve copyright, SPDX, attribution, legal notices, public API contracts, tool directives, suppression justifications, shebangs, CI version annotations and consumed documentation. Check generators and source excerpts before edits. Leave vendored and generated output alone.

Example from `dcdb0ea9d` — two reminders to synchronize the formatter gave way to `test_format_job_checks_the_trees_native_formats` in `factory/quality/test_native.py`. It compares the actual workflow pathspec with the planner's list. A test that looks for the reminder would miss a broken pathspec.

Run `python3 -m unittest discover -s factory/quality` and the affected behavior checks. Inspect the diff for changed tokens, continuations and directives. Report what became enforceable, what still needs explanation and any unproven cases. Keep a pure narration sweep separate from a behavior change.
