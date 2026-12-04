"""Comment scanners and prose matchers behind the repo's rules-as-tests."""
from __future__ import annotations

import io
import re
import tokenize
from pathlib import Path
from typing import Callable

ROOT = Path(__file__).resolve().parents[2]

Comments = list[tuple[int, str]]

# One alternation so a single finditer pass skips every literal that could hide a comment marker.
_C_TOKENS = re.compile(
    r'(?P<line>//[^\n]*)|(?P<block>/\*.*?\*/)'
    r'|R"(?P<delim>[^()\\\s]{0,16})\(.*?\)(?P=delim)"'
    r'|"(?:\\.|[^"\\\n])*"'
    r"|(?<=\d)'(?=[0-9a-fA-F])"
    r"|'(?:\\.|[^'\\\n])*'", re.S)

_HARNESS_SCRIPT = re.compile(r"^products/[^/]+/tests/ui/scripts/[^/]+\.txt$")
_C_SUFFIXES = {".h", ".hpp", ".c", ".cpp", ".mm"}
_HASH_SUFFIXES = {".cmake", ".yml", ".yaml", ".sh", ".ps1"}


def c_comments(text: str) -> Comments:
    found: Comments = []
    line, last = 1, 0
    for match in _C_TOKENS.finditer(text):
        kind = match.lastgroup
        if kind not in ("line", "block"):
            continue
        line += text.count("\n", last, match.start())
        last = match.start()
        if kind == "line":
            found.append((line, match.group()[2:]))
        else:
            for offset, part in enumerate(match.group()[2:-2].split("\n")):
                found.append((line + offset, part))
    return found


def python_comments(text: str) -> Comments:
    return [(token.start[0], token.string[1:])
            for token in tokenize.generate_tokens(io.StringIO(text).readline)
            if token.type == tokenize.COMMENT]


def hash_comments(text: str) -> Comments:
    found: Comments = []
    for number, line in enumerate(text.split("\n"), 1):
        if number == 1 and line.startswith("#!"):
            continue
        quote = ""
        for i, char in enumerate(line):
            if quote:
                if char == quote:
                    quote = ""
            elif char in "'\"":
                quote = char
            elif char == "#" and (i == 0 or line[i - 1] in " \t"):
                found.append((number, line[i + 1:]))
                break
    return found


def comment_scanner(path: str) -> Callable[[str], Comments] | None:
    name = path.rsplit("/", 1)[-1]
    suffix = Path(name).suffix
    if suffix in _C_SUFFIXES:
        return c_comments
    if suffix == ".py":
        return python_comments
    if suffix in _HASH_SUFFIXES or name == "CMakeLists.txt" or _HARNESS_SCRIPT.match(path):
        return hash_comments
    return None


def history_number(comment: str) -> bool:
    return bool(re.search(
        r"\bHBA-\d+\b|\bPR\s*#\d+|\bpull request\s*#\d+|\(#\d+\)|\baudit(?: item)?\s+#?\d+", comment, re.I))


def sync_promise(comment: str) -> bool:
    return bool(re.search(
        r"\b(?:keep|keeps|keeping|kept)\b[^.;]*?\bin (?:step|sync) with\b[^.;]*?"
        r"(?:/|\.(?:py|yml|yaml|h|hpp|cpp|mm|cmake|json|mjs|ts|tsx|sh|md|txt)\b)", comment, re.I))


def work_marker(comment: str) -> bool:
    return bool(re.search(r"\b(?:TODO|FIXME|XXX|HACK)\b", comment))
