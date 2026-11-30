# Driving Live 12 in the background

The whole capture runs with the computer-use `app_*` tools on `com.ableton.live` (background mode) plus the two
ScreenCaptureKit tools. Nothing takes the user's screen. Ask for full-screen control only if a step truly needs
it, and say which step and why.

## What works and what doesn't

| Works in the background | Doesn't |
|---|---|
| Menus via `app_menu` (Live ▸ Quit Live, View ▸ Zoom to Time Selection, View ▸ Device View, View ▸ Plug-In Windows) | Clicks on Live's own canvas (arrangement, clips, knobs) |
| Transport and device buttons by AX (`app_click` with `element_index`) | Anything that activates Live: after Live has been front and lost focus, its floating plug-in windows hide until Live is relaunched |
| An AX click inside the plug-in window right after one `app_screenshot` of it | Repeated `app_screenshot`s of the plug-in window: one is fine, more make it hide seconds later |
| A raw coordinate click inside the plug-in window when the control isn't in the AX tree (Cutline's PLAY pill) | Checking the plug-in window with `app_screenshot` during a take: use `snap` |

Bash has Screen Recording permission, not Accessibility, so `rec`/`snap` (ScreenCaptureKit) record only
Live's windows and Live's audio, wherever Live sits in the window stack.

## Per-take routine

1. `app_menu` Live ▸ Quit Live; if a "Save changes" sheet appears (`app_list_windows` shows a 446x135 window),
   `app_screenshot` it and AX-click "Don't Save". Wait for the process to exit (`until ! pgrep -f "MacOS/Live"`).
2. `open -g "<project>/<set>.als"`, wait until the process exists, then ~15 s for the set to load.
3. `app_list_windows` → the main window id. `app_menu` View ▸ Zoom to Time Selection, View ▸ Device View.
4. `app_screenshot` the main window at a small scale, `app_ax_find` title "plug" → the wrench AXCheckBox
   (≈ (29, 659) in the 1512x787 frame), `app_click` it. Wait 2–3 s.
5. `~/.cache/hba-media/bin/snap com.ableton.live <png> "<Product>/"` — a 2560-wide PNG means the plug-in window
   is up (5120x2880 means it fell back to the full composite: no such window). The `rec` log's `windows:` line,
   or a 1 s probe recording, lists every on-screen Live window with its position.
6. Change the editor view if needed: one `app_screenshot` of the plug-in window (it returns the AX list: view
   tabs, preset arrows), then one AX click. Snap again to confirm.
7. `scripts/capture/take.sh <work> <take> 27 "<Product>/"` then at once `app_batch` on the main window:
   Stop, Stop (returns to bar 1), Play. Element indices were Play [18], Stop [19] in Live 12.4.16; read them
   from the screenshot's AX summary if they move.
8. Wait with an until-loop (not chained sleeps) for `REC_CLOSED` in `takes/<take>.log` and `stills/<take>/DONE`,
   then run `check_takes.py`.

Quit and relaunch Live for every take: it is the only reliable way to get the plug-in window back, and it
resets the playhead and any state the previous take changed.

## Capture tools (scripts/capture, built by setup.sh into ~/.cache/hba-media/bin)

Commands here run from the skill directory, like SKILL.md's.

- `rec <bundle> <seconds> <out.mov> [fps]` — records the display with only Live's windows (black elsewhere) at
  5120x2880 plus Live's audio. Also writes `<out>.wav` (float, lossless — the edit uses this, not the mov's
  audio) and logs `FIRST_VIDEO_PTS`/`FIRST_AUDIO_PTS` (their difference syncs picture to the wav), the window
  list (as soon as capture starts), `REC_DONE`, and `REC_CLOSED` once the wav is finalised. Captured audio is scaled by the macOS output volume; mastering normalises it.
- `snap <bundle> <out.png> [window title substring]` — lossless still of one window (title match) or of all of
  Live's windows composited on black.
- `snaploop.sh` / `take.sh` — stills every ~0.3 s during a take: `p-<time>.png` plug-in window, `f-<time>.png`
  composite every third pass.

## Failures seen, and fixes

- **"Stream failed to start audio"** from `rec`: record a 2 s probe take first; the next one works.
- **Plug-in window gone after a click on Live** or after Live was activated: quit and relaunch; there is no
  in-session fix.
- **Lineage** re-centres its window and activates Live about 3 s after it opens. Expect its window somewhere
  other than WinPos; `build_video.py` reads the real position from each take's log, and `takes.<take>.window`
  overrides it.
- **Live loads an old system copy** of the plug-in from `/Library/Audio/Plug-Ins/VST3`: check versions in both
  folders before capturing (Live's Log.txt prints "plugin processor successfully loaded: ... vX.Y.Z").
- **Plug-in windows never appear, for every plug-in, even right after a fresh launch** (seen 2026-11-30 after a
  reboot; Live's log shows the device restored and no editor error). Not solved yet. What didn't help: toggling
  the wrench, View ▸ Plug-In Windows, relaunching. Next things to try: have the user bring Live forward once and
  open any plug-in window by hand, quit, then relaunch from the background; check Live ▸ Settings ▸ Plug-Ins
  (auto-hide, multiple windows); ask the user for full-screen control for one wrench click. Write down what
  works here.
- **Live's log**: `~/Library/Preferences/Ableton/Live <version>/Log.txt` — device restore lines, plug-in
  versions, load errors.
