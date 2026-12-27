#!/usr/bin/env python3
"""Take a turn for one heavy command: build_slot.py [--queue NAME] [--slots N] -- <command...>

Agents in many worktrees share each computer. Builds beyond what its cores can carry slow every other build, and tests
that watch a clock then fail. This waits for a free slot in the queue, runs the command and exits with its status. The
queue `mac` (the default) is this computer, with a slot for every five cores; any other is one slot, such as a side
machine this computer drives. A command started inside a slot runs in that slot."""

from __future__ import annotations

import argparse
import contextlib
import os
import re
import signal
import subprocess
import sys
import time
from collections.abc import Generator, Sequence
from pathlib import Path

try:
    import fcntl
except ImportError:  # Windows, whose builds the Mac queues
    fcntl = None

HERE = "mac"
HELD = "HBA_BUILD_SLOTS_HELD"
POLL_SECONDS = 1.0
STOP_SECONDS = 2.0


def slot_folder() -> Path:
    """One folder for every session of this user: TMPDIR differs between sessions."""
    return Path(os.environ.get("HBA_BUILD_SLOT_DIR") or Path.home() / ".cache" / "hba-build-slots")


def default_slots(queue: str) -> int:
    # On 16 cores, the last of four builds ends as soon with three slots as with none, and the other three a third sooner.
    # With two slots the last ends later: a build's own long compiles leave cores idle.
    return max(1, (os.cpu_count() or 1) // 5) if queue == HERE else 1


@contextlib.contextmanager
def slot(queue: str, slots: int, folder: Path) -> Generator[tuple[int, ...]]:
    """Hold one of the queue's `slots` locks while the block runs, and give the descriptors that hold it. A command
    given them holds the lock too: were this process killed, the slot would stay taken until all it started had ended.
    The system frees a lock when its last holder ends, however it ends, so none is ever left behind."""
    if fcntl is None:
        yield ()
        return
    folder.mkdir(parents=True, exist_ok=True)
    waiting_since = None
    while True:
        for number in range(1, slots + 1):
            with (folder / f"{queue}-{number}.lock").open("a", encoding="utf-8") as lock:
                try:
                    fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
                except BlockingIOError:
                    continue
                if waiting_since is not None:
                    waited = time.monotonic() - waiting_since
                    print(f"build_slot: {queue} is free after {waited:.0f} s", file=sys.stderr, flush=True)
                try:
                    yield (lock.fileno(),)
                finally:
                    # Closing would leave it with a process the finished command left running, such as a build server.
                    fcntl.flock(lock, fcntl.LOCK_UN)
                return
        if waiting_since is None:
            waiting_since = time.monotonic()
            print(f"build_slot: {queue} is busy; waiting for a turn", file=sys.stderr, flush=True)
        time.sleep(POLL_SECONDS)


class Stopped(Exception):
    """This process was told to stop, by signal `number`."""

    def __init__(self, number: int) -> None:
        super().__init__(number)
        self.number = number


def stop_group(process: subprocess.Popen[bytes], number: int) -> None:
    """Pass the signal to the command and all it started, and wait for them to end: past STOP_SECONDS they are killed."""
    deadline = time.monotonic() + STOP_SECONDS
    with contextlib.suppress(ProcessLookupError, PermissionError):  # macOS refuses a group that has only ended members
        os.killpg(process.pid, number)
        while True:
            process.poll()
            os.killpg(process.pid, 0 if time.monotonic() < deadline else signal.SIGKILL)
            time.sleep(0.05)
    process.wait()


def run(command: Sequence[str], held: Sequence[str], locks: Sequence[int] = ()) -> int:
    """The command's exit status as a shell reports it. The command leads a process group of its own, so that stopping
    this process stops a shell and the build it runs, and no build outlives its slot."""
    environment = {**os.environ, HELD: ",".join(held)}
    if fcntl is None:
        return subprocess.run(command, env=environment, check=False).returncode

    def stop(number: int, _: object) -> None:
        raise Stopped(number)

    # One that is ignored already stays so: nohup ignores SIGHUP.
    stops = (signal.SIGINT, signal.SIGTERM, signal.SIGHUP, signal.SIGQUIT)
    heard = [n for n in stops if signal.getsignal(n) != signal.SIG_IGN]
    # A signal that comes while the command starts is kept until there is a process to pass it to.
    early: list[int] = []
    for number in heard:
        signal.signal(number, lambda told, _: early.append(told))
    process = subprocess.Popen(command, env=environment, start_new_session=True, pass_fds=locks)
    try:
        for number in heard:
            signal.signal(number, stop)
        if early:
            raise Stopped(early[0])
        status = process.wait()
    except Stopped as told:
        for number in heard:
            signal.signal(number, signal.SIG_IGN)
        stop_group(process, told.number)
        return 128 + told.number
    return status if status >= 0 else 128 - status


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--queue", default=HERE)
    parser.add_argument("--slots", type=int)
    parser.add_argument("command", nargs=argparse.REMAINDER)
    args = parser.parse_args(argv)
    command = args.command[1:] if args.command[:1] == ["--"] else args.command
    slots = default_slots(args.queue) if args.slots is None else args.slots
    if not command or slots < 1 or not re.fullmatch(r"[\w-]+", args.queue):
        parser.error("give a plain queue name, at least one slot, and a command after --")
    held = [queue for queue in os.environ.get(HELD, "").split(",") if queue]
    if args.queue in held:
        return run(command, held)
    with slot(args.queue, slots, slot_folder()) as locks:
        return run(command, [*held, args.queue], locks)


if __name__ == "__main__":
    sys.exit(main())
