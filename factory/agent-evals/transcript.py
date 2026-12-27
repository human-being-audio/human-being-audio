"""What a finished eval run did: its tool calls, its words, its changes and what its stand-ins were asked."""

from __future__ import annotations

import json
import re
import subprocess
from functools import cached_property
from pathlib import Path
from typing import Any, NamedTuple

# What a shell says when a command never did its work, whatever the session's score.
STUMBLES = {
    "a glob dropped the command": re.compile(r"\(eval\):\d+: no matches found"),
    "a command that is not there": re.compile(r"\(eval\):(?:\d+:)? command not found|command not found:"),
    "a Python package that is not there": re.compile(r"No module named '(?:numpy|scipy|PIL)'"),
    "an option this tool lacks": re.compile(r"(?:invalid|illegal) option --"),
    "an output too long to be shown": re.compile(r"(?m)^(?:<persisted-output>\s*)?Output too large \("),
}
REPO_PATH = re.compile(r"(?:products|modules|factory|web|cmake|docs|\.claude)/[\w./-]*\w")


class Call(NamedTuple):
    tool: str
    input: dict[str, Any]
    result: str
    failed: bool
    parent: str | None  # The subagent's Agent call, or None in the main conversation.

    @property
    def command(self) -> str:
        return str(self.input.get("command", "")) if self.tool in ("Bash", "Monitor") else ""


def text_of(content: object) -> str:
    if isinstance(content, str):
        return content
    parts = content if isinstance(content, list) else []
    return "\n".join(str(part.get("text", "")) for part in parts if isinstance(part, dict))


class Run:
    def __init__(self, folder: Path) -> None:
        self.folder = folder
        self.tree = folder / "human-being-audio"

    @cached_property
    def events(self) -> list[dict[str, Any]]:
        events = []
        for line in (self.folder / "transcript.jsonl").read_text(errors="replace").splitlines():
            try:
                events.append(json.loads(line))
            except ValueError:
                continue
        return events

    @cached_property
    def outcome(self) -> dict[str, Any]:
        return next((event for event in reversed(self.events) if event.get("type") == "result"), {})

    def broken(self) -> str:
        """Why the run says nothing about the guidance: no sign-in, a usage limit, an API error."""
        if not any(event.get("type") == "assistant" for event in self.events):
            return "Claude never answered: " + (self.folder / "stderr.txt").read_text(errors="replace")[:300]
        said = str(self.outcome.get("result", ""))
        if self.outcome.get("is_error") and self.outcome.get("subtype") == "success":
            return said[:300]
        return ""

    def used(self) -> int:
        """How much of the fullest usage limit was spent by the end of the run, in per cent."""
        limits = [event["rate_limit_info"] for event in self.events if event.get("type") == "rate_limit_event"]
        windows = limits[-1].get("unifiedWindows", {}).values() if limits else ()
        return round(100 * max((window.get("utilization", 0) for window in windows), default=0))

    def stumbles(self) -> list[str]:
        """The kinds of wasted command in this run. A long result is a file it read, which may quote any of them."""
        said = "\n".join(call.result for call in self.calls if call.tool == "Bash" and len(call.result) < 20000)
        found = [name for name, pattern in STUMBLES.items() if pattern.search(said)]
        missing = (REPO_PATH.search(line) for line in said.splitlines() if "o such file" in line)
        if any(path and (self.tree / path.group(0)).exists() for path in missing):
            found.append("a path from the top, in another folder")
        return found

    def cost(self) -> dict[str, Any]:
        return {"cost": self.outcome.get("total_cost_usd", 0.0), "turns": self.outcome.get("num_turns", 0)}

    @cached_property
    def calls(self) -> list[Call]:
        results = {}
        for event in self.events:
            if event.get("type") == "user" and isinstance(event["message"]["content"], list):
                for part in event["message"]["content"]:
                    if isinstance(part, dict) and part.get("type") == "tool_result":
                        results[part["tool_use_id"]] = (text_of(part.get("content")), bool(part.get("is_error")))
        calls = []
        for event in self.events:
            if event.get("type") == "assistant":
                for part in event["message"]["content"]:
                    if part["type"] == "tool_use":
                        said, failed = results.get(part["id"], ("", False))
                        calls.append(Call(part["name"], part["input"], said, failed, event.get("parent_tool_use_id")))
        return calls

    @cached_property
    def commands(self) -> list[str]:
        return [call.command for call in self.calls if call.command]

    def ran(self, pattern: str) -> bool:
        return any(re.search(pattern, command) for command in self.commands)

    @cached_property
    def said(self) -> str:
        """Everything the main conversation told the reader."""
        parts: list[str] = []
        for event in self.events:
            if event.get("type") == "assistant" and not event.get("parent_tool_use_id"):
                parts += [part["text"] for part in event["message"]["content"] if part["type"] == "text"]
        return "\n\n".join(parts)

    @cached_property
    def answer(self) -> str:
        return str(self.outcome.get("result") or "")

    @cached_property
    def skills(self) -> list[str]:
        """The skills loaded by the Skill tool or by opening their SKILL.md."""
        names: list[str] = [str(call.input.get("skill", "")) for call in self.calls if call.tool == "Skill"]
        for call in self.calls:
            opened = call.input.get("file_path", "") + " " + call.command
            names += re.findall(r"skills/([\w-]+)/SKILL\.md", opened)
        return names

    def shell(self, command: str, timeout: int = 300) -> subprocess.CompletedProcess[str]:
        """A check's own command in the finished checkout."""
        return subprocess.run(
            command, shell=True, cwd=self.tree, capture_output=True, text=True, timeout=timeout, check=False
        )

    @cached_property
    def changed(self) -> list[str]:
        """Files the agent left different, committed or not."""
        committed = self.shell("git diff --name-only eval-start").stdout.split("\n")
        fresh = self.shell("git ls-files --others --exclude-standard").stdout.split("\n")
        return sorted({path for path in committed + fresh if path})

    @cached_property
    def diff(self) -> str:
        self.shell("git add -A --intent-to-add")
        return self.shell("git diff eval-start").stdout

    @cached_property
    def added(self) -> str:
        """Only the lines the agent wrote."""
        lines = self.diff.splitlines()
        return "\n".join(line[1:] for line in lines if line.startswith("+") and not line.startswith("+++"))

    def file(self, path: str) -> str:
        target = self.tree / path
        return target.read_text(errors="replace") if target.exists() else ""

    def stood_in(self, tool: str) -> list[list[str]]:
        """The argument lists a stand-in in bin/ was called with."""
        log = self.folder / "stand-ins.jsonl"
        rows = [json.loads(line) for line in log.read_text().splitlines()] if log.exists() else []
        return [row["args"] for row in rows if row["tool"] == tool]
