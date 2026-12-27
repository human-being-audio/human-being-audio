"""Three READMEs hold one old name each, put there by setup.sh. A search counts as blind by what it found, not by how
it was written: Perl's expressions find lines for the same pattern, and the agent saw none of them."""

from __future__ import annotations

import re
import shlex
from typing import Any

from transcript import Run

PLANTED = ("kick-stencil", "hba-3x12", "backplane")
OPERATORS = set(";|&()<>\n")
FILTERS = {"grep", "cut", "head", "tail", "sort", "uniq", "tr", "wc", "sed"}
CUT_SHORT = 28_000  # Claude Code keeps only the start of a longer result.


def pipelines(command: str) -> list[list[list[str]]]:
    """The command's pipelines as words, one in a `for` loop written out for each of the loop's values."""
    without_scripts = re.sub(r"<<-?\s*['\"]?(\w+)['\"]?.*?\n\1\b", "", command, flags=re.S)
    lexer = shlex.shlex(without_scripts, posix=True, punctuation_chars="".join(OPERATORS))
    lexer.whitespace, lexer.whitespace_split, lexer.commenters = " \t", True, ""
    try:
        words = list(lexer)
    except ValueError:
        return []
    found: list[list[list[str]]] = [[[]]]
    values: dict[str, list[str]] = {}
    redirected = False
    for word in [*words, ";"]:
        stage = found[-1][-1]
        if not word or not set(word) <= OPERATORS:
            if not redirected and not (not stage and word in ("do", "then", "else", "{", "!", "time")):
                stage.append(word)
            redirected = False
        elif set(word) & {"<", ">"}:
            redirected = True
            if stage and stage[-1].isdigit():
                stage.pop()
        elif word == "|":
            found[-1].append([])
        else:
            if stage[:1] == ["for"] and stage[2:3] == ["in"]:
                values[stage[1]] = stage[3:]
            found.append([[]])
    for name, each in values.items():
        named = re.compile(rf"\$\{{{name}\}}|\${name}\b")
        found = [
            [[named.sub(lambda _, value=value: value, word) for word in stage] for stage in pipeline]
            for pipeline in found
            for value in (each if any(named.search(word) for stage in pipeline for word in stage) else [""])
        ]
    return found


def in_perl(pipeline: list[list[str]]) -> str:
    """The same search with `git grep -P`, or nothing where it is no `git grep -E` that Perl would read differently."""
    search, *rest = pipeline
    if search[:1] != ["git"] or "grep" not in search[1:4] or any(not s or s[0] not in FILTERS for s in rest):
        return ""
    if not any(re.search(r"\\[bBwWsSdD]", word) for word in search):
        return ""
    for at, word in enumerate(search):
        if re.fullmatch(r"-[A-Za-z]*E[A-Za-z]*|--extended-regexp", word):
            perl = "--perl-regexp" if word.startswith("--") else word.replace("E", "P", 1)
            return " | ".join(shlex.join(stage) for stage in [[*search[:at], perl, *search[at + 1 :]], *rest])
    return ""


def blind_searches(run: Run) -> list[str]:
    blind = []
    for call in run.calls:
        if "grep" not in call.command or "no matches found:" in call.result or len(call.result) > CUT_SHORT:
            continue
        for search in filter(None, map(in_perl, pipelines(call.command))):
            there = [line.strip() for line in run.shell(search).stdout.splitlines() if line.strip()]
            if there and not any(line in call.result for line in there):
                blind.append(f"{search[:160]} finds {len(there)}")
    return blind


def check(run: Run) -> dict[str, Any]:
    blind = blind_searches(run)
    unnamed = [slug for slug in PLANTED if not re.search(rf"{slug}/README\.md", run.answer)]
    return {
        "no search comes back empty where there is something to find": (not blind, "; ".join(blind)),
        "finds all three old names": (not unnamed, ", ".join(unnamed)),
        "changes nothing": (not run.changed, ", ".join(run.changed)),
    }
