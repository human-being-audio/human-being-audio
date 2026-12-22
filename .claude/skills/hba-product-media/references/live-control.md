# Driving Live 12 in the background

The whole capture runs with the computer-use `app_*` tools on `com.ableton.live` (background mode) plus the two
ScreenCaptureKit tools. One step is not background: opening a plug-in window makes Live the active app, and the
window stays up only while Live keeps focus. So each take needs the Mac to itself from the wrench click until
`REC_CLOSED`, about 45 s (see "Live must keep focus during a take"). Ask for full-screen control only if a step
truly needs it, and say which step and why.

## What works and what doesn't

| Works in the background | Doesn't |
|---|---|
| Menus via `app_menu` (Live ▸ Quit Live, View ▸ Zoom to Time Selection, View ▸ Browser, View ▸ Plug-In Windows) | Clicks on Live's own canvas (arrangement, clips, knobs) |
| Transport and device buttons by AX (`app_click` with `element_index`, or a coordinate that lands on the AX element); of these only the device wrench activates Live | Any other app taking focus after the wrench click: Live hides its floating plug-in windows, and they stay hidden until Live is relaunched |
| An AX click inside the plug-in window right after one `app_screenshot` of it | Repeated `app_screenshot`s of the plug-in window: one is fine, more make it hide seconds later |
| A raw coordinate click inside the plug-in window when the control isn't in the AX tree (Cutline's PLAY pill) | Checking the plug-in window with `app_screenshot` during a take: use `snap` |

Bash has Screen Recording permission, not Accessibility, so `rec`/`snap` (ScreenCaptureKit) record only
Live's windows and Live's audio, wherever Live sits in the window stack.

## Live must keep focus during a take

Clicking the device wrench, by AX or by coordinate, makes Live the active app. In testing, `open -g`, the View
menu items and Play/Stop did not. Live's plug-in windows are floating panels that Live hides as soon as it stops
being the active app, and shows again when Live is activated. The `app_*` tools never activate Live, but
`open -a "Ableton Live 12 Suite"` from Bash does, and the hidden plug-in window comes straight back (Cutline,
2026-12-01). A take still works only if no other app takes focus between the wrench click and `REC_CLOSED`.

- Before the first wrench click, tell the user that each take brings Live forward for about 45 s. During that
  time they shouldn't click or type in another app: keystrokes would go to Live, where space starts and stops the
  transport. Ask them to quit Screen Sharing (in testing it took focus back 0.5–1.5 s after most wrench clicks)
  and anything else they're driving, or run the takes while they're away from the Mac.
- Even with nobody at the Mac, the app that was in front before (Chrome, Finder) sometimes took focus back
  0.5 s after the wrench click. So right after it, run `open -a "Ableton Live 12 Suite"`, wait 2 s, then check
  both: `lsappinfo info -only name "$(lsappinfo front)"` names `"Live"`, and `snap` writes a 2560-wide PNG.
- Ask the user to park the pointer off the plug-in window (on the menu bar). The cursor isn't captured, but the
  editor's hover state is: a pointer resting on Cutline's grid put a hover tooltip in every frame.
- After the take, `check_takes.py` counts plug-in stills that fell back to the 5120x2880 composite. Any such still
  means the window hid mid-take, so redo it.
- To see who took focus and when: `/usr/bin/log show --last 5m --style compact --predicate 'process ==
  "runningboardd" AND eventMessage CONTAINS "role to: UserInteractiveFocal"'`. Each line is one app gaining focus.
  (Plain `log` is a zsh builtin, so use the full path.)

Apps that took focus and spoiled a take on 2026-12-08, with nobody at the Mac:

- The Claude desktop app coming forward for a notification or a tool approval. Run
  `open -a "Ableton Live 12 Suite"` immediately before every take, whatever came before.
- pluginval, run by a subagent validating a build, became the front app mid-take. Tell every subagent working
  during a capture session not to run pluginval, Live, `open` or anything else that opens a window, and don't start
  a take while `pgrep -x pluginval` finds one.

Capturing the hidden window doesn't help: ScreenCaptureKit with `onScreenWindowsOnly: false` and a
desktop-independent window filter returns its last frame, and that frame didn't change while the transport played.

## Subagents can't drive Live's menus or the plug-in canvas

Seen with a Sonnet subagent on 2026-12-02 (Pole Field). In the subagent, `app_menu` refused every Live item as
"disabled", even Live ▸ Quit Live, while the parent session's `app_menu` pressed the same items on the same
Live. Raw `app_click`s on the plug-in's canvas (its page tabs) were refused as "in the background" while
`lsappinfo` named Live as the front app. The subagent's AX clicks (the wrench, Stop, Play) and `app_ax_find`
did work, but its Stop/Stop/Play `app_batch` aborted with "user interrupt" twice, starting the transport late.
So the session that holds the user's grant runs the takes: menus, wrench, editor page, `take.sh` and Play,
ending with `app_release`. Subagents do everything else: sets, profiles, the cut, captions,
gallery, site and tests. Also `app_release` Live before a subagent touches it: a window you captured or clicked
stays locked to you.

## Per-take routine

This ran every one of 18 takes on six products in Live 12.4.16 (2026-12-08). Live's main window is 1512x788 in
click coordinates (2560x1335 pt).

1. `app_menu` Live ▸ Quit Live. `app_list_windows`: a 446x135 window is the "Save changes" dialog; `app_batch` on
   it `[screenshot scale 0.5, click element_index 1]` ("Don't Save"). Wait for the process to exit
   (`until ! pgrep -f "MacOS/Live"`).
2. `open -g "<project>/<set>.als"`, wait until the process exists, then 16 s more for the set to load.
3. `app_list_windows` → the main window id. If the main window is a 446x144 dialog, it is the crash-recovery
   prompt ("Live unexpectedly quit… recover your work?"): while it is up every `app_menu` item reports
   "disabled". `app_screenshot` it and AX-click "No" (the set is generated, there is nothing to recover), wait
   ~16 s for the set to load, then list the windows again. Never quit Live with a signal (kill, SIGTERM): the
   next launch shows this prompt. Then `app_menu` View ▸ Zoom to Time Selection.
4. `app_batch` on the main window: `[screenshot scale 0.2, click coordinate [762, 22], click coordinate [171, 660]]`.
   (762, 22) is Re-Enable Automation (see below), (171, 660) the device's wrench. A coordinate click that lands on
   an AX element is sent as AXPress, so no `app_ax_find` is needed; a title filter can't find the wrench anyway,
   as Live withholds its title. The wrench click makes Live the active app: from here until `REC_CLOSED` nobody
   may use another app. If the screenshot shows Live's browser, `app_menu` View ▸ Browser to close it (see "Close
   Live's browser before the takes"); neither click target moves when it closes.
5. Don't press View ▸ Device View: the generated sets open with the device view shown, and the menu item toggles
   it off.
6. Wait 2 s, `open -a "Ableton Live 12 Suite"` (keeps Live in front if another app took focus back), wait 2 s,
   then `~/.cache/hba-media/bin/snap com.ableton.live <png> "<Product>/"`: it must be 2560 wide (5120x2880 means
   it fell back to the full composite: no plug-in window), and `lsappinfo info -only name "$(lsappinfo front)"`
   must name `"Live"`. The `rec` log's `windows:` line, or a 1 s probe recording, lists every on-screen Live
   window with its position.
7. If the take needs another editor page: `app_list_windows` for the 1280x819 plug-in window, then `app_batch` on
   it `[screenshot scale 0.2, click coordinate [x, y]]`. The click goes as raw input and reports "unverified"; it
   works. Do this before the take, never during it.
8. `scripts/capture/take.sh <work> <take> 27 "<Product>/"` and at once `app_click` the main window's Play
   (`element_index` 20 in Live 12.4.16; read it from the step-4 screenshot's AX summary if it moves). A freshly
   loaded set's transport is at 1.1.1, so no Stop is needed. Don't batch Stop, Stop, Play: one such batch failed
   with "window_id no longer belongs…" and the recording ran with no playback.
9. Wait with an until-loop (not chained sleeps) for `REC_CLOSED` in `takes/<take>.log` and `stills/<take>/DONE`,
   run `check_takes.py`, and look at a mid-take still for the right page and for values that moved.

Quit and relaunch Live for every take: it resets the playhead and any state the previous take changed.

## Re-Enable Automation

A generated set whose device state has no `hostProgram` opens with Live's automation overridden: grey envelopes,
Re-Enable Automation lit, and nothing automated moves in the take. Until every product ships the HBA-209 fix
(PR #342), click Re-Enable Automation before each take (step 4); the click does nothing when no automation is
overridden. A take whose mid-take still shows the automated values at rest was recorded overridden: redo it.

## Close Live's browser before the takes

With the browser open, its Plug-ins list names other makers, so the wide and session shots have to be cropped to
start right of it. That crop loses the ruler and the clip names, and puts the title captions over the editor's left
column (see "Wide-shot captions"). With View ▸ Browser off the arrangement fills the width and the whole frame can
be used (HBA-2X9 and Cutline were shot that way). Live remembers the browser's state across launches: check the
step-4 screenshot after each load, press View ▸ Browser only when the browser shows, and turn it back on when the
session is over. The wrench and Re-Enable Automation do not move when the browser closes.

Live's Follow scrolls the arrangement once the playhead passes the middle of the view (about bar 9 of 16), so the
session shots' lanes are whole only in the first half of a take: give `make_gallery.py` an `at` of about 0.6 or
less for `session` items (Cutline's 0.577 picked bar 7.8 of a 27 s take). With the browser closed, the default
`wide` and `session` crops start about 1.5 bars into the arrangement.

## Wide-shot captions

Where a caption box sits over the editor, nothing may show cut off beside it. Either keep the box clear of the
editor (browser closed, full-width crop), or give the take a `mask` in `video.json` that paints the deck's whole left
column in the video's background colour. A take's `mask` replaces the global one, so repeat the capture-badge masks
in it. The .mov's colours differ from the stills' (editor background 0x0c0b0e or 0x0b0b0d in the video, 0x09090b in
the PNGs): sample each.

A caption box's height matters as much as its width: a long title wraps, and the box grows up into the station
labels (Tract Form's "Forty-eight route slots" cut the Voices label; "48 route slots" fits). Check each captioned
frame at full resolution for a label or line cut at the box's top and right edges, and shorten the title or widen
the box (Tract Form and HBA-2X9 520, Cutline 520-560, Livecut Redux 540) until none is. The masks used on 2026-12-08 are in `products.md` (Tract Form, Livecut Redux, Strike Body,
Subprint).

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

- **"Stream failed to start audio"** from `rec`: record a 2 s probe take first; the next one works. Write the
  probe outside `takes/`: `check_takes.py` reads every `.mov` there and stops on one without a log.
- **Plug-in window gone after a click on Live**, or after another app took focus from Live:
  `open -a "Ableton Live 12 Suite"` brings it back; if it doesn't, quit and relaunch.
- **Subprint** re-centres its window and activates Live about 3 s after it opens. Expect its window somewhere
  other than WinPos; `build_video.py` reads the real position from each take's log, and `takes.<take>.window`
  overrides it.
- **Live loads an old system copy** of the plug-in from `/Library/Audio/Plug-Ins/VST3`: check versions in both
  folders before capturing (Live's Log.txt prints "plugin processor successfully loaded: ... vX.Y.Z").
- **Plug-in windows never appear, for every plug-in, even right after a fresh launch** (2026-11-29 and -30;
  Live's log shows the device restored and no editor error). Solved: the window does open, then hides at once,
  because the user was working at the Mac. The wrench clicks made Live the active app, and each time, 0.5–2.6 s
  later, the app they were using took focus back: Screen Sharing three times (0.5–1.5 s), Claude once, Windows
  App once. Live then hid the plug-in window, before `snap` checked for it about 2.5 s after the click. The takes
  on 2026-11-27 ran with nobody using the Mac, so Live kept focus. Fix: keep Live focused for the whole take, as
  described in "Live must keep focus during a take". Ruled out: the ASUS MB14AC display added at the 2026-11-29
  reboot (left of the Studio Display; the window still opens at WinPos on the Studio Display; display IDs
  changed with it, so `rec` now reports display 1 instead of 4), Live's Plug-Ins settings (Live defaults), and a
  macOS update (none). Toggling the wrench again only repeats the gain-then-lose-focus cycle, and View ▸ Plug-In
  Windows can't show a window that Live hid because it lost focus.
- **Live's log**: `~/Library/Preferences/Ableton/Live <version>/Log.txt` — device restore lines, plug-in
  versions, load errors.
