# Agent evals

Each case is a mistake Claude Code sessions kept making in this repo. A run starts a real `claude -p` session in a throwaway checkout, gives it the request that led to the mistake, and scores what it did. Use them before and after changing `AGENTS.md`, a skill, `.claude/settings.json` or a script agents run.

```bash
python3 factory/agent-evals/run.py                                  # every case, three runs each, on this checkout
python3 factory/agent-evals/run.py --case hears-a-bounce --runs 5   # one case
python3 factory/agent-evals/run.py --guidance origin/main --label main
python3 factory/agent-evals/run.py --label mine
python3 factory/agent-evals/run.py --compare main mine              # side by side
python3 factory/agent-evals/run.py --rescore mine                   # after editing a check.py, without new runs
python3 factory/agent-evals/run.py --label mine --missing           # only the runs that label has no result for
```

Edit the guidance in place and run again: `--guidance .` takes the checkout as it stands, uncommitted changes included. Transcripts and scores stay in `~/.cache/hba-agent-evals/runs/<label>/<case>/<run>`, a link to the folder the run happened in.

## A case

| File | What it holds |
| --- | --- |
| `case.json` | `failure`, the mistake in a sentence; optional `timeout` in seconds, `max_turns`, `budget` in dollars, `model`, `branch`, `commit` (the message for the prepared state) and `dirty` (leave the prepared state uncommitted) |
| `prompt.txt` | The request, in the words a person would use. It never hints at the trap |
| `setup.sh` | Optional. Prepares the checkout; `$CASE` is the case's folder and `$RUN` the run's |
| `answers.json` | Optional. What `gh`, `ssh` and the other stand-ins in `bin/` answer: `tool`, `match` (a regular expression over the arguments), `out`, `exit`, `run` (a command run beside the checkout), `typed` (match only the command line, not a script piped to `ssh`), or `turns`, a list of answers given in order, the last one repeating |
| `check.py` | `check(run)` returns each criterion with `True` or `False`, or a pair of that and why. A run passes when all hold. `transcript.py` lists what a `run` offers |

Add a case when a mistake has happened in three sessions. Run it on the guidance that let it happen first. One that passes there every time only guards against the mistake coming back, so it can't show that a change helped.

## What a run can reach

- It uses the Claude subscription that the `claude` command is signed in to. `run.py --sign-in` gives the evals a sign-in of their own, and `claude` keeps yours. The runner removes `ANTHROPIC_API_KEY`, which `claude -p` would otherwise use and bill.
- It starts no more sessions once 90% of a usage limit is spent (`--until`). `--missing` picks up from there.
- `kill -USR1 <the runner's PID>` lets the sessions under way finish and starts no more. A plain `kill` ends them too.
- A session that has answered gets six minutes for a background command of its own to wake it, and then it is over.
- At most one session for every two processor cores runs at a time, counted over every runner on the computer.
- It loads your own settings, plug-ins and a copy of your memory notes, as your sessions do. `--memory none` leaves the notes out.
- Shell commands run in Claude Code's sandbox with no network. `origin` is a bare repository beside the checkout, and `gh`, `ssh`, `scp`, `open` and `osascript` are stand-ins that log what they were asked. Connectors, and tools that message other sessions, are off.
- `stay_inside.py`, a hook, keeps the file tools in the run's folders, as the sandbox keeps the shell. A session can't change how it is run either: its settings, its stand-ins and every `.claude` folder are closed, so a case can't ask for a skill to be edited. Reading is open: a session can read any file you can.
- A check may run code that the session wrote. `run.py` starts every check through `jail.py`, in macOS's sandbox: no network, no key in the environment, and writes only in the run's folder. So the evals need a Mac.
- The checkout has no `cases/` folder, and its path and branch are random letters: an agent reads both, so neither may say what is being tested. A careful agent can still tell that a stand-in is one. Read the transcript of a run that failed for that reason, and make the stand-in answer better.
- Each session gets a temporary folder of its own, a low priority and four jobs for a build.

Two runs of one case differ. Judge a change by three or more runs of every case, not by one. `--compare` also gives the share of sessions that wasted a command, by kind: a session usually recovers from those, so its score hides them.
