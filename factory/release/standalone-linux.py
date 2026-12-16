"""Verify that a packaged standalone paints its instrument in a visible X11 window.

A launch has LAUNCH_SECONDS to paint. Over 203 passes in CI (2026-12-10 to 12-13) the slowest painted in 1.65 s, and
the two that failed never painted at all, so a launch that hasn't painted by then is hung, not slow. One hung launch is
ended and the app launched again, once: a second that paints passes the test with a "Recovered:" line, which
factory/quality/ci_summary.py turns into a warning, so a launch that hangs now and then is seen without failing every
build it runs in. A passing test keeps only its output's first kilobyte in CTest's results, so the line comes second,
after the line that says the editor painted.
"""

import os
import subprocess
import sys
import time
from collections import Counter
from pathlib import Path

from PIL import ImageGrab
from Xlib import X, Xatom, display, error

LAUNCH_SECONDS = 15
LAUNCHES = 2
RECOVERED = "Recovered: "


def why_not_painted(root, window, pid, name, atoms):
    """None when the window is the app's and paints its editor, else what it lacks."""
    try:
        owner = window.get_full_property(atoms["_NET_WM_PID"], Xatom.CARDINAL)
        if owner is None or list(owner.value) != [pid]:
            return f"owned by pid {None if owner is None else list(owner.value)}"
        title = window.get_full_property(Xatom.WM_NAME, X.AnyPropertyType)
        if title is None or title.value != name:
            return f"titled {None if title is None else title.value!r}"
        if window.get_attributes().map_state != X.IsViewable:
            return "not viewable"
        size = window.get_geometry()
        origin = root.translate_coords(window, 0, 0)
    except (error.BadWindow, error.BadDrawable):
        # A client may close between the manager's snapshot and the property request.
        return "closed"
    w, h = size.width, size.height
    if w < 200 or h < 100:
        return f"{w}x{h}"
    # Exclude the title bar, which paints even if the instrument renderer fails.
    region = (origin.x + w // 4, origin.y + h // 4, origin.x + 3 * w // 4, origin.y + 3 * h // 4)
    colours = ImageGrab.grab(bbox=region, xdisplay=os.environ["DISPLAY"]).convert("L").getcolors(16)
    return None if colours is None else f"{w}x{h} at {origin.x},{origin.y}, {len(colours)} shades inside"


def process_state(app):
    """The app's exit code, or its scheduler state from /proc, for a failure to report."""
    code = app.poll()
    if code is not None:
        return f"exited with {code}"
    try:
        status = Path(f"/proc/{app.pid}/status").read_text().splitlines()
    except OSError as e:
        return f"running, /proc unreadable: {e}"
    keep = ("State", "Threads", "VmRSS", "voluntary_ctxt_switches", "nonvoluntary_ctxt_switches")
    return "running: " + ", ".join(line.replace("\t", " ") for line in status if line.split(":")[0] in keep)


def thread_waits(pid, proc=Path("/proc")):
    """Each of the app's threads by name and the kernel function it sleeps in, counted: where a hung app is stuck."""
    waits = Counter()
    for task in sorted((proc / str(pid) / "task").glob("*")):
        try:
            name = (task / "comm").read_text().strip()
            wchan = (task / "wchan").read_text().strip()
        except OSError:
            continue
        waits[f"{name} in {wchan if wchan not in ('', '0') else 'no wait'}"] += 1
    return ", ".join(f"{count} × {wait}" if count > 1 else wait for wait, count in waits.items()) or "none readable"


def launch(executable, window_title, screen, root, atoms):
    """None when the app painted its editor in LAUNCH_SECONDS, else why not. The app is ended either way."""
    started = time.monotonic()
    seen = {}
    with subprocess.Popen([executable]) as app:
        try:
            while app.poll() is None and time.monotonic() < started + LAUNCH_SECONDS:
                clients = root.get_full_property(atoms["_NET_CLIENT_LIST"], Xatom.WINDOW)
                for xid in [] if clients is None else clients.value:
                    window = screen.create_resource_object("window", xid)
                    reason = why_not_painted(root, window, app.pid, window_title.encode(), atoms)
                    if reason is None:
                        print(f"{window_title} opened and painted its editor in {time.monotonic() - started:.2f} s")
                        return None
                    seen[xid] = reason
                time.sleep(0.1)
            windows = "; ".join(f"{xid:#x}: {reason}" for xid, reason in seen.items()) or "none listed"
            state = process_state(app)
            threads = "" if app.poll() is not None else f" Threads: {thread_waits(app.pid)}."
            return (
                f"did not paint its editor in {time.monotonic() - started:.1f} s. Process: {state}.{threads} "
                f"Windows the manager listed, last seen: {windows}"
            )
        finally:
            if app.poll() is None:
                app.terminate()
                try:
                    app.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    app.kill()


def verify(executable, title=None):
    window_title = title or executable.name
    screen = display.Display()
    root = screen.screen().root
    atoms = {name: screen.intern_atom(name) for name in ("_NET_CLIENT_LIST", "_NET_WM_PID")}
    failures = []
    try:
        for attempt in range(1, LAUNCHES + 1):
            failure = launch(executable, window_title, screen, root, atoms)
            if failure is None:
                if failures:
                    print(
                        f"{RECOVERED}{window_title} painted its editor on launch {attempt} of {LAUNCHES}. "
                        + " ".join(f"Launch {n} {why}." for n, why in enumerate(failures, 1))
                    )
                return
            failures.append(failure)
    finally:
        screen.close()
    raise RuntimeError(
        f"{window_title} did not paint its editor in any of {LAUNCHES} launches. "
        + " ".join(f"Launch {n} {why}." for n, why in enumerate(failures, 1))
    )


if __name__ == "__main__":
    verify(Path(sys.argv[1]).resolve(), sys.argv[2] if len(sys.argv) > 2 else None)
