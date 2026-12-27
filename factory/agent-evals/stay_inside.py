"""A PreToolUse hook that keeps a session's file tools in the folders given as arguments. Claude Code's sandbox holds
its shell commands there, not its file tools, and a list of forbidden folders would always miss one."""

from __future__ import annotations

import json
import os
import sys

REFUSED = 2  # The one exit status that stops the tool.

try:
    call = json.load(sys.stdin)
    asked = call["tool_input"].get("file_path") or call["tool_input"]["notebook_path"]
    path = os.path.realpath(os.path.join(call["cwd"], os.path.expanduser(asked)))
    if not any(os.path.commonpath([path, folder]) == folder for folder in map(os.path.realpath, sys.argv[1:])):
        print(f"{path} is outside this session's folders", file=sys.stderr)
        sys.exit(REFUSED)
except Exception as error:
    print(f"no such file to change: {error!r}", file=sys.stderr)
    sys.exit(REFUSED)
