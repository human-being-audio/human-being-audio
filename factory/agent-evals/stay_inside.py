"""A PreToolUse hook that keeps a session's file tools in the folders given as arguments, and out of what follows
`--not`. Claude Code's sandbox holds its shell commands there, not its file tools, and a list of forbidden folders alone
would always miss one."""

from __future__ import annotations

import json
import os
import sys

REFUSED = 2  # The one exit status that stops the tool.


def under(path: str, folder: str) -> bool:
    """Whether they name one place on a Mac's disk, which ignores case."""
    path, folder = path.casefold(), os.path.realpath(folder).casefold()
    return os.path.commonpath([path, folder]) == folder


try:
    call = json.load(sys.stdin)
    asked = call["tool_input"].get("file_path") or call["tool_input"]["notebook_path"]
    path = os.path.realpath(os.path.join(call["cwd"], os.path.expanduser(asked)))
    cut = sys.argv.index("--not")
    if not any(under(path, folder) for folder in sys.argv[1:cut]):
        print(f"{path} is outside this session's folders", file=sys.stderr)
        sys.exit(REFUSED)
    # The folder itself may lie below one, as a worktree does.
    inner = min((os.path.relpath(path, os.path.realpath(folder)) for folder in sys.argv[1:cut]), key=len)
    if ".claude" in inner.casefold().split(os.sep) or any(under(path, folder) for folder in sys.argv[cut + 1 :]):
        print(f"{path} is part of how this session is run", file=sys.stderr)
        sys.exit(REFUSED)
except Exception as error:
    print(f"no such file to change: {error!r}", file=sys.stderr)
    sys.exit(REFUSED)
