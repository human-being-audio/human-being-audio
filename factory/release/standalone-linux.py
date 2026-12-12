"""Verify that a packaged standalone paints its instrument in a visible X11 window."""
import os
from pathlib import Path
import subprocess
import sys
import time

from PIL import ImageGrab
from Xlib import X, Xatom, display, error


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


def verify(executable, title=None):
    window_title = title or executable.name
    started = time.monotonic()
    deadline = started + 30
    screen = display.Display()
    root = screen.screen().root
    atoms = {name: screen.intern_atom(name) for name in ("_NET_CLIENT_LIST", "_NET_WM_PID")}
    seen = {}
    try:
        with subprocess.Popen([executable]) as app:
            try:
                while app.poll() is None and time.monotonic() < deadline:
                    clients = root.get_full_property(atoms["_NET_CLIENT_LIST"], Xatom.WINDOW)
                    for xid in [] if clients is None else clients.value:
                        window = screen.create_resource_object("window", xid)
                        reason = why_not_painted(root, window, app.pid, window_title.encode(), atoms)
                        if reason is None:
                            print(f"{window_title} opened and painted its editor "
                                  f"in {time.monotonic() - started:.2f} s")
                            return
                        seen[xid] = reason
                    time.sleep(0.1)
                windows = "; ".join(f"{xid:#x}: {reason}" for xid, reason in seen.items()) or "none listed"
                raise RuntimeError(f"{window_title} did not paint its editor in "
                                   f"{time.monotonic() - started:.1f} s. Process: {process_state(app)}. "
                                   f"Windows the manager listed, last seen: {windows}")
            finally:
                if app.poll() is None:
                    app.terminate()
    finally:
        screen.close()


if __name__ == "__main__":
    verify(Path(sys.argv[1]).resolve(), sys.argv[2] if len(sys.argv) > 2 else None)
