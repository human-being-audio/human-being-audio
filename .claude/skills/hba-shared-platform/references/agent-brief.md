# Brief for an agent moving one pattern across the products

Fill in the `<…>` parts, then add the ticket's own section: the files the agent may touch, the products in scope,
the exact semantics to keep, and the numbers to measure. This common part held for five parallel agents
across the catalogue.

---

You are implementing `<ticket>` of `<project>` in the Human Being Audio monorepo. The orchestrating session owns
GitHub, Linear and the merge queue. You implement, verify and commit locally on your branch, then report. You do
not push, open a pull request, comment on Linear or change a ticket's state.

## Start
1. You are in your own git worktree. Run `git switch -c <branch> <base>`. Build on `<base>` and diff against it:
   `git diff --stat <base>...HEAD`.
2. Read `AGENTS.md` at the root (every rule there applies). Grep `factory/quality/repo_rules.py` for the files and
   identifiers you change.
3. Read the code before you design anything. Ground framework behaviour in the pinned sources under
   `~/.cache/CPM/` (JUCE, Visage, Catch2), never in memory.

## Others are working beside you
Other agents implement the other tickets, each in its own worktree from `<base>`, and the orchestrator merges every
branch into one pull request. To keep that merge clean:
- Change only the files your ticket names, plus whatever a compile fix forces.
- Outside those, you may add one line each, in the existing style, to `modules/CMakeLists.txt` and
  `modules/*/CMakeLists.txt`, to register a shared header.
- Leave `AGENTS.md` to the orchestrator. Two agents' sub-bullets added at one place under a module there conflict.
  Put the entry your header needs, and any path of its that you moved, in your report.
- Keep scripts and renders in `<scratch>/<ticket>/`. Leave every other worktree and the main checkout untouched.
- Set work aside with a commit. Leave `git stash` alone: its stack is shared with every worktree.

## Keep your work safe
Commit on your branch after each product or step: work-in-progress commits are fine, because the orchestrator
squashes. A paused agent's worktree can disappear, and only commits survive. If a hook refuses a write, commit what
you have and report it.

## What the change keeps
- Audio output, preset bytes, session recall, host parameter order and every saved key (parameter IDs, ModDest
  keys, preset JSON keys) stay exactly as they are. If a refactor would change a number that a test or a preset
  canon checks, stop and report. Never regenerate the expectations.
- Audio-thread code keeps `HBA_NONBLOCKING`, allocates nothing and takes no lock.
- Every module source file starts with the SPDX line. Comments say why, in the present tense, with no ticket
  numbers. `kHue` stays in each `theme.h`, `presets/programs.txt` stays append-only, and `factory/` stays
  Python 3.9. The repo rules check some of these, not all: run them, and keep the rest by hand.
- Write modern C++20 and pass the deletion test: a deep interface with several real callers. Deleting code beats
  adding it.

## Build and test
ccache hits across worktrees by itself: configuring writes its settings into the build folder. Export no `CCACHE_*`
variable. `CCACHE_BASEDIR` stops that file being written, and `CCACHE_MAXSIZE` in one shell is undone by the next.

- Build products one at a time, from `products/<slug>`, with the dev and engine presets as in `AGENTS.md`. Keep at
  most three build folders, delete each once it passes, and delete all of yours before you report. Disk is
  shared with the other agents.
- Run every build and test suite through `python3 factory/quality/build_slot.py -- <command>`, which waits its turn
  with the other agents' builds. Start it in the background and let its exit wake you; don't poll with `sleep`.
- If you touch `modules/`: run the modules suite and every product's dev preset, unless your ticket narrows it.
- If you change an engine API: build `factory/showcase` and keep `research/` compiling.
- If presets, `parameters.json` or quoted code move: run `npm test` in `web/`.
- Always run the repo rules: `python3 -m unittest discover -s factory/quality`.
- Format only the lines you changed, with clang-format 22, against `<base>` (the command is in `AGENTS.md`).
- The queue builds all affected products on Linux, Windows and macOS. Check shared headers before pushing.
  With `$(brew --prefix llvm@22)/bin/clang++ -fsyntax-only` and the flags from `compile_commands.json`,
  syntax-check a translation unit that includes each header you changed, in a product you touched and in one you
  did not.

## Prove and measure
- Prove that what the change keeps is kept: the byte, table, render and picture comparisons your ticket names, run
  on old and new code side by side.
- Record before and after: `git diff --stat <base>...HEAD`, the line counts of the target files at `<base>` and at
  HEAD, and any counts the ticket asks for.

## Finish
Commit in the repo's style: the subject `<ticket>: <what is now true, in plain words>` and a body of a few lines
saying what changed and why, with no attribution lines. Your last message, under about 400 words, gives:
- the branch, the worktree path and the commit SHAs;
- the measured numbers;
- every check you ran, with the products built and their pass and fail counts;
- what you could not verify, and why;
- the `AGENTS.md` lines your change needs;
- any decision the founder should know about.
