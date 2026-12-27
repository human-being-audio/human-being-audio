"""Runs a command in macOS's sandbox: no network, and writes only where it is told. A finished run's folder holds
whatever its session left there, so everything that runs code from it, or git in it, goes through here."""

from __future__ import annotations

import contextlib
import os
import shutil
import signal
import subprocess
import tempfile
from collections.abc import Sequence
from pathlib import Path

RULES = """(version 1)
(allow default)
(deny network*)
(deny appleevent-send)
(deny lsopen)
(deny job-creation)
(deny signal)
(allow signal (target same-sandbox))
(deny file-write*)
(allow file-write* (literal "/dev/null") (literal "/dev/tty") {places})
"""
KEPT = ("HOME", "USER", "LOGNAME", "PATH", "LANG")


def jailed(
    command: Sequence[str], folder: Path, uv_cache: Path | None = None, timeout: float = 1800
) -> subprocess.CompletedProcess[str]:
    """The command run in `folder`, which it may change. Its environment holds no key of yours."""
    # Short, since a socket's path may have only 104 characters on a Mac.
    temp = os.path.realpath(tempfile.mkdtemp(prefix="hba-score-", dir="/tmp"))
    places = [os.path.realpath(folder), temp]
    environment = {name: os.environ[name] for name in KEPT if name in os.environ}
    environment.update(TMPDIR=temp, PYTHONDONTWRITEBYTECODE="1")
    if uv_cache:
        places.append(os.path.realpath(uv_cache))
        environment.update(UV_CACHE_DIR=str(uv_cache), UV_OFFLINE="1", UV_TOOL_DIR=f"{temp}/uv-tools")
    given = [part for n, place in enumerate(places) for part in ("-D", f"PLACE{n}={place}")]
    allowed = " ".join(f'(subpath (param "PLACE{n}"))' for n in range(len(places)))
    try:
        with subprocess.Popen(
            ["/usr/bin/sandbox-exec", *given, "-p", RULES.format(places=allowed), *command],
            cwd=places[0],
            env=environment,
            stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            start_new_session=True,
        ) as started:
            try:
                said, complained = started.communicate(timeout=timeout)
            finally:
                with contextlib.suppress(ProcessLookupError, PermissionError):
                    os.killpg(started.pid, signal.SIGKILL)
        return subprocess.CompletedProcess(command, started.returncode, said, complained)
    finally:
        shutil.rmtree(temp, ignore_errors=True)
